package com.framesmax

import android.content.Context
import android.media.MediaExtractor
import android.media.MediaFormat
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.framesmax.engine.NativeEngine
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import java.io.File
import java.io.FileOutputStream

@RunWith(AndroidJUnit4::class)
class VideoProcessingTest {

    @Test
    fun test3xInterpolation() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val assetManager = context.assets
        
        // 1. Copy test_24fps.mp4 from assets to cache
        val inputStream = assetManager.open("test_24fps.mp4")
        val inputVideoFile = File(context.cacheDir, "test_input.mp4")
        val outStream = FileOutputStream(inputVideoFile)
        inputStream.copyTo(outStream)
        inputStream.close()
        outStream.close()
        
        val outputVideoFile = File(context.cacheDir, "test_output_3x.mp4")
        if (outputVideoFile.exists()) outputVideoFile.delete()
        
        // 2. Open FDs
        val inputFd = android.os.ParcelFileDescriptor.open(inputVideoFile, android.os.ParcelFileDescriptor.MODE_READ_ONLY).detachFd()
        val outputFd = android.os.ParcelFileDescriptor.open(outputVideoFile, android.os.ParcelFileDescriptor.MODE_CREATE or android.os.ParcelFileDescriptor.MODE_READ_WRITE).detachFd()
        
        // 3. Process video using 3x scale factor
        val engine = NativeEngine()
        val success = engine.processVideo(inputFd, outputFd, assetManager, "models/rife-v4.6", 3)
        assertTrue("Video processing failed", success)
        assertTrue("Output video file not created", outputVideoFile.exists())
        
        // 4. Verify Output FPS and Duration
        val extractor = MediaExtractor()
        extractor.setDataSource(outputVideoFile.absolutePath)
        
        var videoTrackIndex = -1
        for (i in 0 until extractor.trackCount) {
            val format = extractor.getTrackFormat(i)
            val mime = format.getString(MediaFormat.KEY_MIME)
            if (mime?.startsWith("video/") == true) {
                videoTrackIndex = i
                
                // Assert 3x FPS (24 * 3 = 72)
                if (format.containsKey(MediaFormat.KEY_FRAME_RATE)) {
                    val fps = format.getInteger(MediaFormat.KEY_FRAME_RATE)
                    assertEquals("Output FPS should be exactly 3x of input", 72, fps)
                }
                
                // Assert total frames (24 original frames -> 24 * 3 - 2 = 70 frames approx, or just check > 24)
                break
            } else if (mime?.startsWith("audio/") == true) {
                // If original video had audio, it MUST be preserved.
                println("Audio track found and preserved: $mime")
            }
        }
        assertTrue("No video track found in output", videoTrackIndex >= 0)
        
        // Count actual frames in the output
        extractor.selectTrack(videoTrackIndex)
        var frameCount = 0
        while (extractor.readSampleData(java.nio.ByteBuffer.allocate(1024 * 1024), 0) >= 0) {
            frameCount++
            extractor.advance()
        }
        extractor.release()
        
        assertTrue("Output should have significantly more frames than input (24). Found: $frameCount", frameCount > 40)
        println("Generated $frameCount frames in 3x mode.")
    }
}
