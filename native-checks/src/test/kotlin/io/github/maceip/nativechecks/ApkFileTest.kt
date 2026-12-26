package io.github.maceip.nativechecks

import java.io.File
import java.util.zip.CRC32
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlin.test.AfterTest
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals

class ApkFileTest {
    private val file = File.createTempFile("test", ".apk")

    @AfterTest
    fun delete() {
        file.delete()
    }

    @Test
    fun readsEntriesAndTheirPositions() {
        val stored = ByteArray(5000) { it.toByte() }
        val compressed = ByteArray(100_000) { (it / 1000).toByte() }
        ZipOutputStream(file.outputStream()).use { zip ->
            zip.setComment("A comment moves the end record away from the end")
            zip.putNextEntry(ZipEntry("compressed").apply { extra = byteArrayOf(1, 2, 0, 0) })
            zip.write(compressed)
            zip.putNextEntry(
                ZipEntry("stored").apply {
                    method = ZipEntry.STORED
                    size = stored.size.toLong()
                    crc = CRC32().apply { update(stored) }.value
                },
            )
            zip.write(stored)
        }

        ApkFile(file).use { apk ->
            assertEquals(listOf("compressed", "stored"), apk.entries.map { it.name })
            assertEquals(listOf(true, false), apk.entries.map { it.isCompressed })
            assertContentEquals(compressed, apk.read(apk.entries[0]))
            assertContentEquals(stored, apk.read(apk.entries[1]))
            val offset = apk.entries[1].dataOffset.toInt()
            assertContentEquals(stored, file.readBytes().copyOfRange(offset, offset + stored.size))
        }
    }
}
