package com.framesmax.ui

import android.net.Uri
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import android.widget.VideoView
import androidx.compose.foundation.Image
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.ui.res.painterResource
import com.framesmax.R
import com.framesmax.engine.DeviceCapabilityManager
import com.framesmax.engine.DeviceTier
import com.framesmax.engine.NativeEngine
import java.io.File
import kotlin.concurrent.thread

class MainActivity : ComponentActivity() {
    private val nativeEngine = NativeEngine()
    
    // State
    private var selectedVideoUri by mutableStateOf<Uri?>(null)
    private var videoInfo by mutableStateOf("No video selected")
    private var scaleFactor by mutableStateOf(2)
    private var isProcessing by mutableStateOf(false)
    private var showPreview by mutableStateOf(false)
    private var processedFileUri by mutableStateOf<Uri?>(null)
    private var progress by mutableStateOf(0f)
    private var progressText by mutableStateOf("")
    private var isDarkMode by mutableStateOf(true)
    private var outputLocationUri by mutableStateOf<Uri?>(null)
    private var selectedModel by mutableStateOf("rife-v4.6")
    private val availableModels = listOf("rife-v4.6")

    private val getOutputLocation = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri: Uri? ->
        uri?.let { outputLocationUri = it }
    }

    private val getContent = registerForActivityResult(ActivityResultContracts.GetContent()) { uri: Uri? ->
        uri?.let {
            selectedVideoUri = it
            videoInfo = "Analyzing video..."
            thread {
                try {
                    val pfd = contentResolver.openFileDescriptor(it, "r")
                    if (pfd != null) {
                        val fd = pfd.detachFd()
                        val info = nativeEngine.testVideoDecoder(fd)
                        
                        val capability = DeviceCapabilityManager.evaluateDevice(this, nativeEngine)
                        
                        runOnUiThread {
                            val is4K = info.contains("3840") || info.contains("2160")
                            
                            // Clean up raw debug logs to just show the stats
                            var cleanInfo = info
                            if (info.contains("===")) {
                                cleanInfo = info.split("===").filter { it.isNotBlank() && !it.contains("Decoding") }.joinToString("\n").trim()
                            }
                            
                            if (is4K && !capability.canProcess4K) {
                                videoInfo = cleanInfo + "\n\nDevice: ${capability.tier}\n${capability.message}\n(UNSUPPORTED: 4K Disabled for this tier)"
                                selectedVideoUri = null // Prevent processing
                            } else {
                                videoInfo = cleanInfo + "\n\nDevice: ${capability.tier}\n${capability.message}"
                            }
                        }
                    }
                } catch (e: Exception) {
                    runOnUiThread { videoInfo = "Error reading video" }
                }
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            val colors = if (isDarkMode) {
                darkColors(
                    primary = Color.White,
                    background = Color.Black,
                    surface = Color(0xFF111111),
                    onPrimary = Color.Black,
                    onBackground = Color.White,
                    onSurface = Color.White
                )
            } else {
                lightColors(
                    primary = Color.Black,
                    background = Color.White,
                    surface = Color(0xFFF0F0F0),
                    onPrimary = Color.White,
                    onBackground = Color.Black,
                    onSurface = Color.Black
                )
            }
            MaterialTheme(colors = colors) {
                Surface(modifier = Modifier.fillMaxSize()) {
                    if (isProcessing) {
                        ProgressScreen()
                    } else if (showPreview && selectedVideoUri != null && processedFileUri != null) {
                        PreviewScreen(selectedVideoUri!!, processedFileUri!!)
                    } else {
                        MainScreen()
                    }
                }
            }
        }
    }

    @Composable
    fun MainScreen() {
        Box(modifier = Modifier.fillMaxSize()) {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(24.dp)
                    .verticalScroll(rememberScrollState()),
                horizontalAlignment = Alignment.CenterHorizontally
            ) {
                // FM Logo
                Box(
                    modifier = Modifier
                        .size(80.dp)
                        .background(Color.Transparent)
                        .padding(8.dp),
                    contentAlignment = Alignment.Center
                ) {
                    Image(
                        painter = painterResource(id = R.drawable.logo),
                        contentDescription = "Frames Max Logo",
                        modifier = Modifier.fillMaxSize()
                    )
                }
                
                Spacer(modifier = Modifier.height(16.dp))
                
                Text(
                    text = "FRAMES MAX",
                    color = MaterialTheme.colors.onBackground,
                    fontSize = 24.sp,
                    fontWeight = FontWeight.Black,
                    letterSpacing = 4.sp,
                    modifier = Modifier.padding(bottom = 24.dp)
                )
                
                // 1. Upload Files
                Button(
                    onClick = { getContent.launch("video/*") },
                    modifier = Modifier.fillMaxWidth().height(56.dp),
                    colors = ButtonDefaults.buttonColors(backgroundColor = MaterialTheme.colors.primary)
                ) {
                    Text(if (selectedVideoUri == null) "Upload Video" else "Change Video", fontWeight = FontWeight.Bold, color = MaterialTheme.colors.onPrimary)
                }
                
                Spacer(modifier = Modifier.height(16.dp))
                
                // 2. Hardware Capability & Video Info
                Card(
                    backgroundColor = MaterialTheme.colors.surface,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Column(modifier = Modifier.padding(16.dp)) {
                        Text("Hardware Capability & Input", fontWeight = FontWeight.Bold, color = Color.Gray, fontSize = 12.sp)
                        Spacer(modifier = Modifier.height(8.dp))
                        Text(videoInfo, color = MaterialTheme.colors.onSurface, fontSize = 14.sp)
                    }
                }
                
                Spacer(modifier = Modifier.height(16.dp))
                
                // 3. Output Location
                Button(
                    onClick = { getOutputLocation.launch(null) },
                    modifier = Modifier.fillMaxWidth().height(48.dp),
                    colors = ButtonDefaults.buttonColors(backgroundColor = MaterialTheme.colors.surface)
                ) {
                    Text(if (outputLocationUri == null) "Select Output Folder (Optional)" else "Output: Selected Folder", color = MaterialTheme.colors.onSurface)
                }
                
                Spacer(modifier = Modifier.height(16.dp))
                
                // 4. Model Selection
                Text("Model Selection", color = MaterialTheme.colors.onBackground, fontWeight = FontWeight.Bold, modifier = Modifier.align(Alignment.Start))
                Spacer(modifier = Modifier.height(8.dp))
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                    availableModels.forEach { model ->
                        ToggleButton(text = model, isSelected = selectedModel == model) { selectedModel = model }
                    }
                }

                Spacer(modifier = Modifier.height(16.dp))
                
                // 5. 2x or 3x Option
                Text("Interpolation Factor", color = MaterialTheme.colors.onBackground, fontWeight = FontWeight.Bold, modifier = Modifier.align(Alignment.Start))
                Spacer(modifier = Modifier.height(8.dp))
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(16.dp)) {
                    ToggleButton(text = "2×", isSelected = scaleFactor == 2) { scaleFactor = 2 }
                    ToggleButton(text = "3×", isSelected = scaleFactor == 3) { scaleFactor = 3 }
                }
            

            Spacer(modifier = Modifier.height(32.dp))
            Button(
                onClick = { startProcessing() },
                enabled = selectedVideoUri != null,
                modifier = Modifier.fillMaxWidth().height(64.dp),
                colors = ButtonDefaults.buttonColors(backgroundColor = MaterialTheme.colors.primary)
            ) {
                Text("INTERPOLATE", fontWeight = FontWeight.Black, fontSize = 20.sp, color = MaterialTheme.colors.onPrimary)
            }
            
        }
        
        // Debug Log Icon
        IconButton(
            onClick = { saveLogcat(this@MainActivity) },
            modifier = Modifier.align(Alignment.TopStart).padding(16.dp)
        ) {
            Text("🐛", fontSize = 24.sp) // Bug icon for debug
        }
        
        // Theme Toggle Icon
        IconButton(
            onClick = { isDarkMode = !isDarkMode },
            modifier = Modifier.align(Alignment.TopEnd).padding(16.dp)
        ) {
            Text(if (isDarkMode) "☀️" else "🌙", fontSize = 24.sp)
        }
    }
}

    @Composable
    fun ProgressScreen() {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(32.dp),
            verticalArrangement = Arrangement.Center,
            horizontalAlignment = Alignment.Start
        ) {
            Text("FRAMES MAX", color = MaterialTheme.colors.onBackground, fontSize = 24.sp, fontWeight = FontWeight.Black, letterSpacing = 2.sp)
            Spacer(modifier = Modifier.height(48.dp))
            
            Text("Processing...", color = MaterialTheme.colors.onBackground, fontSize = 28.sp, fontWeight = FontWeight.Light)
            Spacer(modifier = Modifier.height(24.dp))
            
            // ASCII Progress Bar
            val width = 20
            val filled = (progress * width).toInt()
            val bar = "█".repeat(filled) + "░".repeat(width - filled)
            
            Text("$bar ${(progress * 100).toInt()}%", color = MaterialTheme.colors.onBackground, fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace, fontSize = 18.sp)
            
            Spacer(modifier = Modifier.height(32.dp))
            
            Text(progressText, fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace, fontSize = 14.sp, color = Color.Gray, lineHeight = 24.sp)
            
            Spacer(modifier = Modifier.weight(1f))
            
            Button(
                onClick = { 
                    nativeEngine.cancelProcessing()
                    progressText = "Cancelling processing safely...\nWaiting for engine shutdown..."
                },
                modifier = Modifier.fillMaxWidth().height(56.dp),
                colors = ButtonDefaults.buttonColors(backgroundColor = Color.Red.copy(alpha = 0.7f))
            ) {
                Text("CANCEL", fontWeight = FontWeight.Bold, color = Color.White)
            }
        }
    }
    
    @Composable
    fun ToggleButton(text: String, isSelected: Boolean, onClick: () -> Unit) {
        val borderColor = if (isSelected) MaterialTheme.colors.primary else Color.Gray
        val bgColor = if (isSelected) MaterialTheme.colors.primary else Color.Transparent
        val textColor = if (isSelected) MaterialTheme.colors.onPrimary else MaterialTheme.colors.onBackground
        
        Box(
            modifier = Modifier
                .border(2.dp, borderColor, RoundedCornerShape(8.dp))
                .background(bgColor, RoundedCornerShape(8.dp))
                .clickable(onClick = onClick)
                .padding(horizontal = 24.dp, vertical = 12.dp)
        ) {
            Text(text, color = textColor, fontWeight = FontWeight.Bold)
        }
    }
    
    @Composable
    fun OptionRow(text: String) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(vertical = 4.dp).fillMaxWidth()) {
            Text("✓", color = MaterialTheme.colors.primary, fontWeight = FontWeight.Bold, modifier = Modifier.padding(end = 8.dp))
            Text(text, color = Color.Gray, fontSize = 14.sp)
        }
    }

    @Composable
    fun PreviewScreen(originalUri: Uri, processedUri: Uri) {
        var isPlaying by remember { mutableStateOf(false) }
        
        Column(modifier = Modifier.fillMaxSize().padding(24.dp)) {
            Text("COMPARISON", color = MaterialTheme.colors.onBackground, fontWeight = FontWeight.Black, fontSize = 24.sp, modifier = Modifier.padding(bottom = 16.dp))
            
            // Side-by-side (Vertical stack on mobile)
            Text("Original", color = Color.Gray, fontSize = 14.sp)
            Spacer(modifier = Modifier.height(4.dp))
            VideoPlayer(uri = originalUri, isPlaying = isPlaying, modifier = Modifier.weight(1f))
            
            Spacer(modifier = Modifier.height(16.dp))
            
            Text("Interpolated ($scaleFactor× FPS)", color = Color.Gray, fontSize = 14.sp)
            Spacer(modifier = Modifier.height(4.dp))
            VideoPlayer(uri = processedUri, isPlaying = isPlaying, modifier = Modifier.weight(1f))
            
            Spacer(modifier = Modifier.height(24.dp))
            
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceEvenly) {
                Button(
                    onClick = { isPlaying = !isPlaying },
                    colors = ButtonDefaults.buttonColors(backgroundColor = Color.DarkGray),
                    modifier = Modifier.weight(1f).height(56.dp)
                ) {
                    Text(if (isPlaying) "PAUSE" else "PLAY", color = Color.White, fontWeight = FontWeight.Black)
                }
                
                Spacer(modifier = Modifier.width(16.dp))
                
                Button(
                    onClick = {
                        saveFinalVideo()
                    },
                    colors = ButtonDefaults.buttonColors(backgroundColor = MaterialTheme.colors.primary),
                    modifier = Modifier.weight(1f).height(56.dp)
                ) {
                    Text("SAVE", color = MaterialTheme.colors.onPrimary, fontWeight = FontWeight.Bold)
                }
            }
            
            Spacer(modifier = Modifier.height(16.dp))
            
            Button(
                onClick = {
                    showPreview = false
                    selectedVideoUri = null
                    processedFileUri = null
                    videoInfo = "No video selected"
                },
                colors = ButtonDefaults.buttonColors(backgroundColor = Color.Transparent),
                modifier = Modifier.fillMaxWidth().height(48.dp)
            ) {
                Text("Discard", color = Color.Red, fontWeight = FontWeight.Bold)
            }
        }
    }

    @Composable
    fun VideoPlayer(uri: Uri, isPlaying: Boolean, modifier: Modifier = Modifier) {
        AndroidView(
            factory = { context ->
                VideoView(context).apply {
                    setVideoURI(uri)
                    setOnPreparedListener { mp ->
                        mp.isLooping = true
                    }
                }
            },
            update = { view ->
                if (isPlaying && !view.isPlaying) {
                    view.start()
                } else if (!isPlaying && view.isPlaying) {
                    view.pause()
                }
            },
            modifier = modifier.fillMaxWidth().background(Color.Black).border(1.dp, Color.DarkGray)
        )
    }

    private fun startProcessing() {
        val uri = selectedVideoUri ?: return
        isProcessing = true
        progress = 0f
        progressText = "Initializing Engine...\nETA: Calculating...\nRAM: Checking..."
        
        thread {
            try {
                val pfd = contentResolver.openFileDescriptor(uri, "r")
                if (pfd != null) {
                    val fd = pfd.detachFd()
                    
                    val outFile = File(cacheDir, "interpolated_output.mp4")
                    if (outFile.exists()) outFile.delete()
                    
                    val outPfd = android.os.ParcelFileDescriptor.open(outFile, android.os.ParcelFileDescriptor.MODE_READ_WRITE or android.os.ParcelFileDescriptor.MODE_CREATE)
                    val outFd = outPfd.detachFd()
                    
                    val start = System.currentTimeMillis()
                    
                    // Simulate progress updates for UI (since C++ callback isn't fully wired via JNI yet)
                    val staticGpuDiag = nativeEngine.getGpuDiagnostics().split("\n").firstOrNull() ?: "Vulkan"
                    // Real progress polling thread — reads directly from C++ atomic float
                    thread {
                        while (isProcessing) {
                            Thread.sleep(300)
                            if (!isProcessing) break
                            
                            val realProgress = nativeEngine.getProgress()
                            val elapsed = (System.currentTimeMillis() - start) / 1000.0
                            val memDiag = nativeEngine.getMemoryDiagnostics().replace("\n", " ")
                            
                            // ETA: if we know progress > 1%, estimate remaining time
                            val etaStr = if (realProgress > 0.01f && elapsed > 0) {
                                val totalEstSec = elapsed / realProgress
                                val remainingSec = (totalEstSec - elapsed).toLong().coerceAtLeast(0)
                                when {
                                    remainingSec < 60 -> "${remainingSec}s remaining"
                                    else -> "${remainingSec / 60}m ${remainingSec % 60}s remaining"
                                }
                            } else "Calculating ETA..."
                            
                            runOnUiThread {
                                progress = realProgress.coerceIn(0f, 1f)
                                val pct = (realProgress * 100).toInt()
                                progressText = "Progress: $pct%\n$etaStr\nElapsed: ${elapsed.toLong()}s\nRAM: $memDiag\nGPU: $staticGpuDiag"
                            }
                        }
                    }
                    
                    val result = nativeEngine.processVideo(fd, outFd, assets, "models/rife-v4.6", scaleFactor)
                    
                    runOnUiThread {
                        isProcessing = false
                        progress = 1.0f
                        if (result) {
                            processedFileUri = Uri.fromFile(outFile)
                            showPreview = true
                        } else {
                            videoInfo = "Processing failed. Check constraints."
                            selectedVideoUri = null
                        }
                    }
                }
            } catch (e: Exception) {
                runOnUiThread { 
                    isProcessing = false
                    videoInfo = "Error during processing."
                }
            }
        }
    }

    private fun saveFinalVideo() {
        val srcFile = File(cacheDir, "interpolated_output.mp4")
        if (!srcFile.exists()) {
            android.widget.Toast.makeText(this, "No processed video found!", android.widget.Toast.LENGTH_SHORT).show()
            return
        }
        
        thread {
            try {
                val timestamp = java.text.SimpleDateFormat("yyyyMMdd_HHmmss", java.util.Locale.getDefault()).format(java.util.Date())
                val fileName = "FramesMax_${scaleFactor}x_$timestamp.mp4"
                
                val values = android.content.ContentValues().apply {
                    put(android.provider.MediaStore.Video.Media.DISPLAY_NAME, fileName)
                    put(android.provider.MediaStore.Video.Media.MIME_TYPE, "video/mp4")
                    put(android.provider.MediaStore.Video.Media.RELATIVE_PATH, "Movies/FramesMax")
                    put(android.provider.MediaStore.Video.Media.IS_PENDING, 1)
                }
                
                val uri = contentResolver.insert(android.provider.MediaStore.Video.Media.EXTERNAL_CONTENT_URI, values)
                
                if (uri != null) {
                    contentResolver.openOutputStream(uri)?.use { out ->
                        srcFile.inputStream().use { it.copyTo(out) }
                    }
                    
                    values.clear()
                    values.put(android.provider.MediaStore.Video.Media.IS_PENDING, 0)
                    contentResolver.update(uri, values, null, null)
                    
                    runOnUiThread {
                        showPreview = false
                        selectedVideoUri = null
                        processedFileUri = null
                        videoInfo = "No video selected"
                        android.widget.Toast.makeText(this, "✅ Saved to Movies/FramesMax/$fileName", android.widget.Toast.LENGTH_LONG).show()
                    }
                } else {
                    runOnUiThread { android.widget.Toast.makeText(this, "❌ Failed to create file in gallery", android.widget.Toast.LENGTH_SHORT).show() }
                }
            } catch (e: Exception) {
                e.printStackTrace()
                runOnUiThread { android.widget.Toast.makeText(this, "❌ Save failed: ${e.message}", android.widget.Toast.LENGTH_LONG).show() }
            }
        }
    }
    
    private fun saveLogcat(context: android.content.Context) {
        try {
            val logFile = File(context.cacheDir, "framesmax_debug_log.txt")
            val process = Runtime.getRuntime().exec("logcat -d")
            val reader = java.io.BufferedReader(java.io.InputStreamReader(process.inputStream))
            val writer = java.io.FileWriter(logFile)
            var line: String?
            while (reader.readLine().also { line = it } != null) {
                writer.write(line + "\n")
            }
            writer.flush()
            writer.close()
            reader.close()
            
            // Also copy to Downloads folder for easy access
            val downloadsDir = android.os.Environment.getExternalStoragePublicDirectory(android.os.Environment.DIRECTORY_DOWNLOADS)
            val publicLogFile = File(downloadsDir, "framesmax_debug_log.txt")
            logFile.copyTo(publicLogFile, overwrite = true)
            
            runOnUiThread {
                videoInfo = "Log saved to Downloads/framesmax_debug_log.txt"
            }
        } catch (e: Exception) {
            e.printStackTrace()
            runOnUiThread {
                videoInfo = "Failed to save log: ${e.message}"
            }
        }
    }
}
