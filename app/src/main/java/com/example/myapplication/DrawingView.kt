package com.example.myapplication

import android.content.Context
import android.graphics.PixelFormat
import android.util.AttributeSet
import android.view.MotionEvent
import android.view.SurfaceHolder
import android.view.SurfaceView
import com.google.android.material.color.MaterialColors
import com.google.android.material.R as MaterialR

/** Shows a [DigitCanvas] and turns touches into strokes on it. */
class DrawingView(context: Context, attrs: AttributeSet?) : SurfaceView(context, attrs) {
    private var lastX = 0f
    private var lastY = 0f

    var canvas: DigitCanvas? = null
        set(value) {
            field = value
            value?.setStyle(
                strokeWidth = resources.getDimension(R.dimen.stroke_width),
                background = MaterialColors.getColor(this, MaterialR.attr.colorSurface),
                ink = MaterialColors.getColor(this, MaterialR.attr.colorOnSurface),
            )
        }

    init {
        holder.setFormat(PixelFormat.RGBA_8888)
        holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) = Unit

            override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
                canvas?.setSurface(holder.surface)
            }

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                canvas?.setSurface(null)
            }
        })
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                // Deliver every touch as it happens instead of once per frame.
                requestUnbufferedDispatch(event)
                lastX = event.x
                lastY = event.y
                strokeTo(event.x, event.y)
            }
            MotionEvent.ACTION_MOVE -> {
                for (i in 0..<event.historySize) {
                    strokeTo(event.getHistoricalX(i), event.getHistoricalY(i))
                }
                strokeTo(event.x, event.y)
            }
            MotionEvent.ACTION_UP -> performClick()
        }
        return true
    }

    // Lint wants every view that handles touches to have this, for accessibility services.
    override fun performClick(): Boolean = super.performClick()

    private fun strokeTo(x: Float, y: Float) {
        val middleX = width / 2f
        val middleY = height / 2f
        canvas?.addSegment(lastX - middleX, lastY - middleY, x - middleX, y - middleY)
        lastX = x
        lastY = y
    }
}
