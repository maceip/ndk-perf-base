package com.example.myapplication

import android.content.res.Configuration
import android.os.Bundle
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.ViewCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.isVisible
import androidx.core.view.updatePadding
import androidx.lifecycle.ViewModel
import androidx.lifecycle.ViewModelProvider
import com.example.myapplication.databinding.ActivityMainBinding

class MainActivity : AppCompatActivity() {
    // Outlives the activity when the screen rotates, and keeps the drawing with it.
    class CanvasViewModel : ViewModel() {
        val canvas = DigitCanvas().also(::addCloseable)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        WindowCompat.enableEdgeToEdge(window)
        super.onCreate(savedInstanceState)

        val binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        // Use dark system bar icons in light mode so they stay readable.
        val nightMode = resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK
        val isLight = nightMode != Configuration.UI_MODE_NIGHT_YES
        WindowCompat.getInsetsController(window, binding.root).apply {
            isAppearanceLightStatusBars = isLight
            isAppearanceLightNavigationBars = isLight
        }

        // Keep controls clear of the bars and cutout while the canvas fills the window.
        ViewCompat.setOnApplyWindowInsetsListener(binding.controls) { view, insets ->
            val bars = insets.getInsets(
                WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout()
            )
            view.updatePadding(bars.left, bars.top, bars.right, bars.bottom)
            insets
        }

        val canvas = ViewModelProvider(this)[CanvasViewModel::class.java].canvas
        binding.drawing.canvas = canvas
        binding.clear.setOnClickListener { canvas.clear() }
        canvas.digit.observe(this) { digit ->
            binding.digit.text = digit?.digitToChar()?.toString()
            binding.prompt.isVisible = digit == null
            binding.clear.isEnabled = digit != null
        }
        canvas.isSupported.observe(this) { isSupported ->
            binding.prompt.setText(if (isSupported) R.string.draw_a_digit else R.string.no_vulkan)
            binding.clear.isVisible = isSupported
        }
    }
}
