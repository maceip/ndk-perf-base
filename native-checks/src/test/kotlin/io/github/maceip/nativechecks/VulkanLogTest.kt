package io.github.maceip.nativechecks

import kotlin.test.Test
import kotlin.test.assertContains
import kotlin.test.assertEquals
import kotlin.test.assertNull

class VulkanLogTest {
    private val loaded = "I/vulkan  : Loaded layer VK_LAYER_KHRONOS_validation\n"

    private fun mistake(id: String) = """
        E/VALIDATION: Validation Error: [ $id ] | MessageID = 0x48ad24c6
        E/VALIDATION: vkQueuePresentKHR(): images must be in the right layout.
    """.trimIndent() + "\n"

    @Test
    fun reportsEachMistakeOnce() {
        val mistakes = findVulkanMistakes(loaded + mistake("VUID-1") + mistake("VUID-2") + mistake("VUID-1"))!!
        assertEquals(2, mistakes.size)
        assertContains(mistakes[0], "VUID-1")
        assertContains(mistakes[0], "images must be in the right layout")
    }

    @Test
    fun tellsNoMistakesFromNotChecked() {
        assertEquals(emptyList(), findVulkanMistakes(loaded))
        assertNull(findVulkanMistakes("D/vulkan  : searching for layers\n"))
    }
}
