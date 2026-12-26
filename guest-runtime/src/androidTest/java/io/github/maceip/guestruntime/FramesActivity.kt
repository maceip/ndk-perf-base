package io.github.maceip.guestruntime

import android.app.Activity
import android.os.Bundle
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.WindowManager
import java.util.concurrent.CompletableFuture

/** Has a surface that fills the screen. */
class FramesActivity : Activity() {
    val surface = CompletableFuture<SurfaceHolder>()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val view = SurfaceView(this)
        view.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) = Unit

            override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                surface.complete(holder)
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) = Unit
        })
        setContentView(view)
    }
}
