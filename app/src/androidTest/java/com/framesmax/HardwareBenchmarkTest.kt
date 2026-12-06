package com.framesmax

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.framesmax.engine.NativeEngine
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import android.util.Log

@RunWith(AndroidJUnit4::class)
class HardwareBenchmarkTest {

    private val TAG = "HardwareBenchmark"

    @Test
    fun benchmarkAllResolutions() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val engine = NativeEngine()
        
        Log.d(TAG, "=== HARDWARE BENCHMARK STARTED ===")
        Log.d(TAG, engine.getGpuDiagnostics())
        
        val loadStart = System.currentTimeMillis()
        assertTrue(engine.initializeInterpolationEngine())
        assertTrue(engine.loadModel(context.assets, "models/rife-v4.6"))
        val loadEnd = System.currentTimeMillis()
        Log.d(TAG, "Model Load Time: ${loadEnd - loadStart} ms")
        
        // 1. 1080p 30 -> 60 (2x)
        runBenchmark(engine, 1920, 1080, "1080p")
        
        // 2. 2160x2160 60 -> 120 (2x)
        runBenchmark(engine, 2160, 2160, "2160x2160")
        
        engine.releaseEngine()
        Log.d(TAG, "=== HARDWARE BENCHMARK COMPLETED ===")
    }
    
    private fun runBenchmark(engine: NativeEngine, width: Int, height: Int, label: String) {
        Log.d(TAG, "--- Benchmarking $label ($width x $height) ---")
        
        // Generate blank frame data (RGB 8-bit)
        val frameSize = width * height * 3
        val frameA = ByteArray(frameSize)
        val frameB = ByteArray(frameSize)
        
        val iterations = 10
        var totalInferenceTime = 0L
        
        Log.d(TAG, "Initial Memory: ${engine.getMemoryDiagnostics().replace('\n', ' ')}")
        
        // Warmup
        engine.processFramePair(frameA, frameB, width, height)
        
        for (i in 1..iterations) {
            val start = System.currentTimeMillis()
            val result = engine.processFramePair(frameA, frameB, width, height)
            val elapsed = System.currentTimeMillis() - start
            totalInferenceTime += elapsed
            assertTrue("Inference failed for $label", result.isNotEmpty())
        }
        
        val avgInferenceMs = totalInferenceTime / iterations
        val estimatedFps = 1000.0 / avgInferenceMs
        
        Log.d(TAG, "Result $label:")
        Log.d(TAG, "Average RIFE Inference Time: $avgInferenceMs ms")
        Log.d(TAG, "Theoretical Max Generation FPS: ${String.format("%.2f", estimatedFps)}")
        Log.d(TAG, "Final Memory: ${engine.getMemoryDiagnostics().replace('\n', ' ')}")
        Log.d(TAG, engine.getProcessingStats())
    }
}
