package com.example.myapplication

import android.os.Bundle
import androidx.appcompat.app.AppCompatActivity
import com.example.myapplication.databinding.ActivityMainBinding

class MainActivity : AppCompatActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val binding = ActivityMainBinding.inflate(layoutInflater)
        setContentView(binding.root)

        // Example of a call to a native method
        binding.sampleText.text = stringFromJNI()
    }

    // Members of a companion block compile to JVM statics, so native code receives this class
    // rather than an instance of a companion object.
    companion {
        /**
         * A native method that is implemented by the 'app' native library, which is packaged with
         * this application.
         */
        external fun stringFromJNI(): String
    }

    // Companion blocks can't have initializers, so loading the library stays in the companion
    // object. Both are initialized with the class, before stringFromJNI() can be called.
    companion object {
        init {
            System.loadLibrary("app")
        }
    }
}
