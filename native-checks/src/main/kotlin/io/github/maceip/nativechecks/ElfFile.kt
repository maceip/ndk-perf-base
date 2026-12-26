package io.github.maceip.nativechecks

import java.nio.ByteBuffer
import java.nio.ByteOrder

internal const val PAGE_16_KB: Long = 16 * 1024

/** The parts of a 64-bit ELF file that decide whether it works on devices with 16 KB pages. */
internal class ElfFile private constructor(private val segments: List<Segment>) {
    private class Segment(
        val type: Int,
        val flags: Int,
        val address: ULong,
        val memorySize: ULong,
        val alignment: ULong,
    ) {
        val end get() = address + memorySize
    }

    /** Why this file doesn't work with 16 KB pages, or null if it does. */
    fun problemWith16KbPages(): String? {
        val page = PAGE_16_KB.toULong()
        val smallest = segments.filter { it.type == PT_LOAD }.minOfOrNull { it.alignment }
        if (smallest != null && smallest < page) {
            return "is built for ${smallest / 1024u} KB pages"
        }
        // The linker makes this part read-only in whole pages, so data that shares its last page
        // can't be written to any more.
        for (relro in segments.filter { it.type == PT_GNU_RELRO }) {
            if (relro.end % page == 0uL) continue
            val sharesPage = segments.any {
                it.type == PT_LOAD && it.flags and PF_W != 0 &&
                    relro.address >= it.address && relro.end < it.end
            }
            if (sharesPage) return "has writable data in the same 16 KB page as its read-only data (RELRO)"
        }
        return null
    }

    companion object {
        private const val PT_LOAD = 1
        private const val PT_GNU_RELRO = 0x6474e552
        private const val PF_W = 2

        /** Returns null if this isn't a 64-bit ELF file. Android only uses 16 KB pages for those. */
        fun parse(bytes: ByteArray): ElfFile? {
            val isElf64 = bytes.size >= 64 && bytes[0] == 0x7f.toByte() && bytes[1] == 'E'.code.toByte() &&
                bytes[2] == 'L'.code.toByte() && bytes[3] == 'F'.code.toByte() && bytes[4] == 2.toByte()
            if (!isElf64) return null
            // Every Android ABI is little-endian.
            val data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
            val tableOffset = data.getLong(32).toInt()
            val entrySize = data.getShort(54).toInt()
            val count = data.getShort(56).toInt() and 0xffff
            return ElfFile(
                List(count) {
                    val entry = tableOffset + it * entrySize
                    Segment(
                        type = data.getInt(entry),
                        flags = data.getInt(entry + 4),
                        address = data.getLong(entry + 16).toULong(),
                        memorySize = data.getLong(entry + 40).toULong(),
                        alignment = data.getLong(entry + 48).toULong(),
                    )
                },
            )
        }
    }
}
