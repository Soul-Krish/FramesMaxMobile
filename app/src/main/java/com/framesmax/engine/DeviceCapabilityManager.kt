package com.framesmax.engine

import android.app.ActivityManager
import android.content.Context
import android.util.Log

enum class DeviceTier {
    HIGH,
    MEDIUM,
    LOW
}

data class DeviceCapability(
    val tier: DeviceTier,
    val canProcess4K: Boolean,
    val recommendedTileSize: Int,
    val message: String
)

object DeviceCapabilityManager {
    
    fun evaluateDevice(context: Context, engine: NativeEngine): DeviceCapability {
        val activityManager = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val memoryInfo = ActivityManager.MemoryInfo()
        activityManager.getMemoryInfo(memoryInfo)
        
        val totalRamMb = memoryInfo.totalMem / (1024 * 1024)
        val availRamMb = memoryInfo.availMem / (1024 * 1024)
        val cpuCores = Runtime.getRuntime().availableProcessors()
        
        val gpuDiag = engine.getGpuDiagnostics()
        val hasVulkan = gpuDiag.contains("Vulkan", ignoreCase = true) && !gpuDiag.contains("None", ignoreCase = true)
        
        Log.d("DeviceCapability", "RAM: $totalRamMb MB Total, $availRamMb MB Avail. Cores: $cpuCores. Vulkan: $hasVulkan")
        
        // Tier Classification
        val tier: DeviceTier
        val canProcess4K: Boolean
        val tileSize: Int
        val msg: String
        
        if (totalRamMb >= 6000 && cpuCores >= 8 && hasVulkan) {
            tier = DeviceTier.HIGH
            canProcess4K = true
            tileSize = 0 // 0 means full-resolution GPU inference for 1080p, but C++ engine will auto-tile 4K.
            msg = "HIGH-END DEVICE: Hardware supports full-resolution GPU interpolation."
        } else if (totalRamMb >= 3000 && cpuCores >= 4) {
            tier = DeviceTier.MEDIUM
            canProcess4K = availRamMb >= 800 // Need at least 800MB free for 4K tiling
            tileSize = 960
            msg = "MID-RANGE DEVICE: Engaging memory-efficient tiled inference for stability."
        } else {
            tier = DeviceTier.LOW
            canProcess4K = false
            tileSize = 512
            msg = "LOW-END DEVICE: Using smaller processing chunks and CPU fallback. Processing will be slow."
        }
        
        return DeviceCapability(tier, canProcess4K, tileSize, msg)
    }
}
