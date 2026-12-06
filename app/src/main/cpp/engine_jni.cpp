#include <jni.h>
#include <string>
#include <android/log.h>
#include "interpolation_controller.h"
#include "gpu_backend.h"

#define LOG_TAG "FramesMax_JNI"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

extern "C" JNIEXPORT jstring JNICALL
Java_com_framesmax_engine_NativeEngine_getEngineVersion(JNIEnv* env, jobject /* this */) {
    LOGD("getEngineVersion called from JNI");
    std::string version = "1.0.0-dev";
    return env->NewStringUTF(version.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_framesmax_engine_NativeEngine_getGpuDiagnostics(JNIEnv* env, jobject /* this */) {
    LOGD("getGpuDiagnostics called from JNI");
    GpuBackend gpu;
    std::string diag = gpu.getDiagnostics();
    return env->NewStringUTF(diag.c_str());
}

#include "memory_manager.h"

extern "C" JNIEXPORT jstring JNICALL
Java_com_framesmax_engine_NativeEngine_getMemoryDiagnostics(JNIEnv* env, jobject /* this */) {
    LOGD("getMemoryDiagnostics called from JNI");
    std::string diag = MemoryManager::getDiagnostics();
    return env->NewStringUTF(diag.c_str());
}

#include "video_decoder.h"
#include <sstream>

extern "C" JNIEXPORT jstring JNICALL
Java_com_framesmax_engine_NativeEngine_testVideoDecoder(JNIEnv* env, jobject /* this */, jint fd) {
    VideoDecoder decoder;
    std::stringstream result;
    
    if (!decoder.open(fd)) {
        return env->NewStringUTF("Failed to open video decoder");
    }
    
    VideoInfo info = decoder.getInfo();
    result << "=== Video Info Detected ===\n";
    result << "Width: " << info.width << "\n";
    result << "Height: " << info.height << "\n";
    result << "FPS: " << info.fps << "\n";
    result << "Duration: " << (info.durationUs / 1000000.0) << " seconds\n";
    result << "Codec: " << info.codec << "\n";
    result << "Pixel Format: " << info.pixelFormat << "\n";
    result << "Has Audio: " << (info.hasAudio ? "Yes" : "No") << "\n\n";
    
    result << "=== Decoding First 5 Frames ===\n";
    
    decoder.decodeTest([&result](int frame, long pts, int w, int h) {
        if (frame <= 5) {
            result << "Frame " << frame << ": PTS=" << pts << "us, " << w << "x" << h << "\n";
        }
    });
    
    result << "...\nDecoding test completed successfully (Stopped early to save memory).";
    
    decoder.close();
    
    return env->NewStringUTF(result.str().c_str());
}

static InterpolationController g_engine;

#include <android/asset_manager_jni.h>

extern "C" JNIEXPORT jboolean JNICALL
Java_com_framesmax_engine_NativeEngine_initializeInterpolationEngine(JNIEnv* env, jobject /* this */) {
    return g_engine.initialize();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_framesmax_engine_NativeEngine_loadModel(JNIEnv* env, jobject /* this */, jobject assetManager, jstring modelPath) {
    AAssetManager* mgr = AAssetManager_fromJava(env, assetManager);
    const char* path = env->GetStringUTFChars(modelPath, nullptr);
    bool result = g_engine.loadModel(mgr, path);
    env->ReleaseStringUTFChars(modelPath, path);
    return result;
}

#include "video_processor.h"
#include <fcntl.h>
#include <unistd.h>

static VideoProcessor* g_processor = nullptr;
static std::atomic<float> g_progress{0.0f};

extern "C" JNIEXPORT jboolean JNICALL
Java_com_framesmax_engine_NativeEngine_processVideo(JNIEnv* env, jobject /* this */, jint inputFd, jint outputFd, jobject assetManager, jstring modelPath, jint scaleFactor) {
    VideoProcessor processor;
    g_processor = &processor;
    g_progress.store(0.0f);
    
    // Wire up real progress reporting from C++ to the atomic float
    processor.setProgressCallback([](float p) {
        g_progress.store(p);
    });
    
    AAssetManager* mgr = AAssetManager_fromJava(env, assetManager);
    const char* path = env->GetStringUTFChars(modelPath, nullptr);
    
    bool result = processor.processVideo(inputFd, outputFd, path, mgr, scaleFactor);
    
    env->ReleaseStringUTFChars(modelPath, path);
    
    // We close the FDs here, as they were dup'd or passed from Kotlin safely
    ::close(inputFd);
    ::close(outputFd);
    
    g_progress.store(1.0f);
    g_processor = nullptr;
    return result;
}

extern "C" JNIEXPORT jfloat JNICALL
Java_com_framesmax_engine_NativeEngine_getProgress(JNIEnv* env, jobject /* this */) {
    return g_progress.load();
}

extern "C" JNIEXPORT void JNICALL
Java_com_framesmax_engine_NativeEngine_cancelProcessing(JNIEnv* env, jobject /* this */) {
    if (g_processor) {
        g_processor->cancelProcessing();
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_framesmax_engine_NativeEngine_setScaleFactor(JNIEnv* env, jobject /* this */, jfloat scale) {
    g_engine.setScaleFactor(scale);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_framesmax_engine_NativeEngine_getProcessingStats(JNIEnv* env, jobject /* this */) {
    std::string stats = g_engine.getProcessingStats();
    return env->NewStringUTF(stats.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_framesmax_engine_NativeEngine_releaseEngine(JNIEnv* env, jobject /* this */) {
    g_engine.release();
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_framesmax_engine_NativeEngine_processFramePair(JNIEnv* env, jobject /* this */, jbyteArray frame0, jbyteArray frame1, jint width, jint height) {
    jbyte* f0 = env->GetByteArrayElements(frame0, nullptr);
    jbyte* f1 = env->GetByteArrayElements(frame1, nullptr);
    
    std::vector<uint8_t> out(width * height * 3);
    g_engine.processFramePair(reinterpret_cast<uint8_t*>(f0), reinterpret_cast<uint8_t*>(f1), out.data(), width, height, 0.5f);
    
    env->ReleaseByteArrayElements(frame0, f0, JNI_ABORT);
    env->ReleaseByteArrayElements(frame1, f1, JNI_ABORT);
    
    jbyteArray result = env->NewByteArray(out.size());
    env->SetByteArrayRegion(result, 0, out.size(), reinterpret_cast<jbyte*>(out.data()));
    
    return result;
}
