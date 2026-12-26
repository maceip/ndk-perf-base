package com.example.myapplication

import android.os.Bundle
import androidx.appcompat.app.AppCompatActivity
import androidx.core.view.isVisible
import androidx.lifecycle.ViewModel
import androidx.lifecycle.ViewModelProvider
import com.example.myapplication.databinding.ActivityMainBinding

class MainActivity : AppCompatActivity() {
    // Outlives the activity when the screen rotates, and keeps the drawing with it.
    class CanvasViewModel : ViewModel() {
        val canvas = DigitCanvas().also(::addCloseable)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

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
