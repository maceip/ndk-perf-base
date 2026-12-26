package io.github.maceip.nativechecks

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertNotNull
import kotlin.test.assertNull

class ElfFileTest {
    private class Segment(val type: Int, val flags: Int, val address: Long, val memorySize: Long, val alignment: Long)

    private fun elf(vararg segments: Segment, is64Bit: Boolean = true): ByteArray {
        val data = ByteBuffer.allocate(64 + 56 * segments.size).order(ByteOrder.LITTLE_ENDIAN)
        data.put(byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte(), if (is64Bit) 2 else 1))
        data.putLong(32, 64).putShort(54, 56).putShort(56, segments.size.toShort())
        segments.forEachIndexed { i, segment ->
            val at = 64 + 56 * i
            data.putInt(at, segment.type).putInt(at + 4, segment.flags).putLong(at + 16, segment.address)
            data.putLong(at + 40, segment.memorySize).putLong(at + 48, segment.alignment)
        }
        return data.array()
    }

    private fun code(alignment: Long) = Segment(type = 1, flags = 5, address = 0, memorySize = 0xcfaf0, alignment)
    private fun data(memorySize: Long) = Segment(type = 1, flags = 6, address = 0xdfaf0, memorySize, alignment = 0x4000)
    private fun relro(memorySize: Long) = Segment(type = 0x6474e552, flags = 4, address = 0xdfaf0, memorySize, alignment = 1)

    private fun problem(vararg segments: Segment) = assertNotNull(ElfFile.parse(elf(*segments))).problemWith16KbPages()

    @Test
    fun acceptsLargePages() {
        assertNull(problem(code(alignment = 0x4000)))
        assertNull(problem(code(alignment = 0x10000)))
    }

    @Test
    fun findsSmallPages() {
        assertContains(assertNotNull(problem(code(alignment = 0x1000))), "4 KB")
        assertContains(assertNotNull(problem(code(alignment = 0x4000), Segment(1, 6, 0xd0000, 16, 0x2000))), "8 KB")
    }

    // The examples in https://developer.android.com/guide/practices/page-sizes.
    @Test
    fun checksRelro() {
        assertContains(assertNotNull(problem(code(0x4000), data(0x4510), relro(0x1510))), "RELRO")
        assertNull(problem(code(0x4000), data(0x4510), relro(0x510)), "It ends on a page boundary")
        assertNull(problem(code(0x4000), data(0x4510)), "There is none")
        assertNull(problem(code(0x4000), data(0x1510), relro(0x1510)), "Nothing comes after it")
    }

    @Test
    fun ignoresOtherFiles() {
        assertNull(ElfFile.parse(elf(code(0x1000), is64Bit = false)))
        assertNull(ElfFile.parse(ByteArray(0)))
        assertNull(ElfFile.parse("#!/bin/sh\n".repeat(20).toByteArray()))
    }
}
