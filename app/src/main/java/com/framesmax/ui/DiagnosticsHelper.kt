package com.framesmax.ui

import android.app.ActivityManager
import android.content.Context
import android.media.MediaCodecList
import android.os.Build
import android.os.Environment
import android.os.StatFs
import java.util.Locale

object DiagnosticsHelper {
    fun getOsInfo(): String {
        return "Android Version: ${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT})"
    }

    fun getCpuInfo(): String {
        val abis = Build.SUPPORTED_ABIS.joinToString(", ")
        val cores = Runtime.getRuntime().availableProcessors()
        return "CPU Architecture: ${Build.CPU_ABI}\nABIs: $abis\nCPU Cores: $cores"
    }

    fun getMemoryInfo(context: Context): String {
        val activityManager = context.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val memoryInfo = ActivityManager.MemoryInfo()
        activityManager.getMemoryInfo(memoryInfo)
        
        val totalRam = memoryInfo.totalMem / (1024 * 1024)
        val availRam = memoryInfo.availMem / (1024 * 1024)
        return "Total RAM: $totalRam MB\nAvailable RAM: $availRam MB"
    }

    fun getStorageInfo(): String {
        val stat = StatFs(Environment.getExternalStorageDirectory().path)
        val availableBytes = stat.availableBlocksLong * stat.blockSizeLong
        val totalBytes = stat.blockCountLong * stat.blockSizeLong
        
        val availableGB = availableBytes / (1024 * 1024 * 1024)
        val totalGB = totalBytes / (1024 * 1024 * 1024)
        return "Available Storage: $availableGB GB / $totalGB GB"
    }

    fun getCodecInfo(): String {
        val codecList = MediaCodecList(MediaCodecList.ALL_CODECS)
        
        val encoders = codecList.codecInfos.filter { codecInfo -> 
            if (!codecInfo.isEncoder) return@filter false
            
            val isHardware = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                codecInfo.isHardwareAccelerated
            } else {
                val name = codecInfo.name.lowercase(Locale.US)
                !(name.startsWith("omx.google.") || name.startsWith("c2.android.") || name.contains(".sw."))
            }
            isHardware
        }
        
        val builder = StringBuilder("Supported Hardware Encoders:\n")
        if (encoders.isEmpty()) {
            builder.append("  None found\n")
        } else {
            encoders.forEach { codecInfo ->
                val types = codecInfo.supportedTypes
                builder.append("  - ${codecInfo.name}:\n")
                types.forEach { type ->
                    builder.append("      Type: $type\n")
                    try {
                        val capabilities = codecInfo.getCapabilitiesForType(type)
                        val videoCaps = capabilities.videoCapabilities
                        if (videoCaps != null) {
                            builder.append("      Max Resolution: ${videoCaps.supportedWidths.upper}x${videoCaps.supportedHeights.upper}\n")
                        }
                    } catch (e: Exception) {
                        builder.append("      (Capabilities not readable)\n")
                    }
                }
            }
        }
        return builder.toString()
    }
}
