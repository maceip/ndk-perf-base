package io.github.maceip.nativechecks

import java.io.Closeable
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.zip.Inflater

/** Reads an APK, including where its files are, which [java.util.zip.ZipFile] doesn't tell. */
internal class ApkFile(file: File) : Closeable {
    class Entry(val name: String, val isCompressed: Boolean, val dataOffset: Long, val compressedSize: Int, val size: Int)

    private val file = RandomAccessFile(file, "r")

    val entries: List<Entry> = readEntries()

    fun read(entry: Entry): ByteArray {
        val stored = readAt(entry.dataOffset, entry.compressedSize).array()
        if (!entry.isCompressed) return stored
        val inflater = Inflater(true)
        try {
            inflater.setInput(stored)
            val bytes = ByteArray(entry.size)
            var length = 0
            while (length < bytes.size) {
                val read = inflater.inflate(bytes, length, bytes.size - length)
                check(read > 0) { "${entry.name} is damaged" }
                length += read
            }
            return bytes
        } finally {
            inflater.end()
        }
    }

    override fun close(): Unit = file.close()

    private fun readEntries(): List<Entry> {
        // The end record is 22 bytes, followed by a comment of up to 64 KB.
        val tailSize = minOf(file.length(), 22L + 0xffff).toInt()
        val tail = readAt(file.length() - tailSize, tailSize)
        val end = (tailSize - 22 downTo 0).firstOrNull { tail.getInt(it) == 0x06054b50 }
            ?: error("Not a zip file")
        val count = tail.getShort(end + 10).toInt() and 0xffff
        val directory = readAt(tail.getInt(end + 16).toUInt().toLong(), tail.getInt(end + 12))

        var position = 0
        return List(count) {
            check(directory.getInt(position) == 0x02014b50) { "The zip directory is damaged" }
            val method = directory.getShort(position + 10).toInt()
            val compressedSize = directory.getInt(position + 20)
            val size = directory.getInt(position + 24)
            val nameLength = directory.getShort(position + 28).toInt() and 0xffff
            val extraLength = directory.getShort(position + 30).toInt() and 0xffff
            val commentLength = directory.getShort(position + 32).toInt() and 0xffff
            val header = directory.getInt(position + 42).toUInt().toLong()
            val name = String(directory.array(), position + 46, nameLength, Charsets.UTF_8)
            position += 46 + nameLength + extraLength + commentLength

            // Padding for alignment is in this copy of the extra field, not in the directory's.
            val local = readAt(header + 26, 4)
            val dataOffset = header + 30 + (local.getShort(0).toInt() and 0xffff) + (local.getShort(2).toInt() and 0xffff)
            Entry(name, isCompressed = method != 0, dataOffset, compressedSize, size)
        }
    }

    private fun readAt(offset: Long, size: Int): ByteBuffer {
        val bytes = ByteArray(size)
        file.seek(offset)
        file.readFully(bytes)
        return ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
    }
}
