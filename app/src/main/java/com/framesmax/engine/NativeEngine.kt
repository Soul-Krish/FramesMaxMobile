package com.framesmax.engine

class NativeEngine {
    init {
        System.loadLibrary("framesmax_engine")
    }

    external fun getEngineVersion(): String
    external fun getGpuDiagnostics(): String
    external fun getMemoryDiagnostics(): String
    external fun testVideoDecoder(fd: Int): String
    // Interpolation Engine API
    external fun initializeInterpolationEngine(): Boolean
    external fun loadModel(assetManager: android.content.res.AssetManager, modelPath: String): Boolean
    external fun processFramePair(frame0: ByteArray, frame1: ByteArray, width: Int, height: Int): ByteArray
    external fun setScaleFactor(scale: Float)
    external fun getProcessingStats(): String
    
    // Full Video Processing API
    external fun processVideo(inputFd: Int, outputFd: Int, assetManager: android.content.res.AssetManager, modelPath: String, scaleFactor: Int): Boolean
    external fun cancelProcessing()
    external fun releaseEngine()
    external fun getProgress(): Float  // Real progress from C++ (0.0 to 1.0)
}
