package io.github.maceip.nativechecks

import org.gradle.api.DefaultTask
import org.gradle.api.file.RegularFileProperty
import org.gradle.api.tasks.OutputFile
import org.gradle.api.tasks.TaskAction
import org.gradle.work.DisableCachingByDefault

/** Writes a manifest that lets Android load Vulkan layers into an app that can't be debugged. */
@DisableCachingByDefault(because = "It only writes a constant")
public abstract class GenerateManifestTask : DefaultTask() {
    @get:OutputFile
    public abstract val manifest: RegularFileProperty

    @TaskAction
    internal fun generate() {
        manifest.get().asFile.writeText(
            """
            <manifest xmlns:android="http://schemas.android.com/apk/res/android">
                <application>
                    <meta-data
                        android:name="com.android.graphics.injectLayers.enable"
                        android:value="true" />
                </application>
            </manifest>
            """.trimIndent(),
        )
    }
}
