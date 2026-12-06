#include "interpolation_controller.h"
#include <gpu.h>
#include <android/log.h>
#include <sstream>
#include <chrono>
#include <algorithm>
#include "memory_manager.h"
#include "warp_layer.h"

#define LOG_TAG "FramesMax_Interpolation"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

InterpolationController::InterpolationController() {
    ncnn::create_gpu_instance();
}

InterpolationController::~InterpolationController() {
    release();
    ncnn::destroy_gpu_instance();
}

bool InterpolationController::initialize() {
    LOGD("Interpolation Engine Initialized");
    useVulkan = ncnn::get_gpu_count() > 0;
    
    rifeNet.opt.use_vulkan_compute = useVulkan;
    rifeNet.opt.use_fp16_packed = true;
    rifeNet.opt.use_fp16_storage = true;
    rifeNet.opt.use_fp16_arithmetic = true;
    
    isInitialized = true;
    framesProcessed = 0;
    totalProcessingTimeMs = 0;
    return true;
}

bool InterpolationController::loadModel(AAssetManager* mgr, const std::string& modelPath) {
    if (!isInitialized) return false;
    
    std::string paramPath = modelPath + ".param";
    std::string binPath = modelPath + ".bin";
    
    auto start = std::chrono::high_resolution_clock::now();
    
    // CRITICAL: Register the rife.Warp custom layer BEFORE loading the model.
    // Without this, ncnn returns nullptr for the layer and instantly crashes.
    rifeNet.register_custom_layer("rife.Warp", WarpLayer::layer_creator, WarpLayer::layer_destroyer);
    LOGD("Registered rife.Warp custom layer");
    
    int retParam = rifeNet.load_param(mgr, paramPath.c_str());
    int retBin = rifeNet.load_model(mgr, binPath.c_str());
    
    auto end = std::chrono::high_resolution_clock::now();
    long loadTime = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    
    if (retParam != 0 || retBin != 0) {
        LOGD("Failed to load model from assets: %d, %d", retParam, retBin);
        return false;
    }
    
    LOGD("Model loaded successfully in %ld ms", loadTime);
    return true;
}

void InterpolationController::setScaleFactor(float scale) {
    currentScale = scale;
}

bool InterpolationController::processFramePairRaw(const ncnn::Mat& in0, const ncnn::Mat& in1, ncnn::Mat& outFrame, float timestep) {
    int width = in0.w;
    int height = in0.h;
    
    int w_pad = (width + 31) / 32 * 32;
    int h_pad = (height + 31) / 32 * 32;
    
    // Normalize to 0~1 range for RIFE IFNet
    ncnn::Mat in0_clone = in0.clone();
    ncnn::Mat in1_clone = in1.clone();
    const float norm_vals[3] = {1/255.f, 1/255.f, 1/255.f};
    in0_clone.substract_mean_normalize(0, norm_vals);
    in1_clone.substract_mean_normalize(0, norm_vals);
    
    ncnn::Mat in0_pad;
    ncnn::copy_make_border(in0_clone, in0_pad, 0, h_pad - height, 0, w_pad - width, ncnn::BORDER_REPLICATE, 0.f);
    ncnn::Mat in1_pad;
    ncnn::copy_make_border(in1_clone, in1_pad, 0, h_pad - height, 0, w_pad - width, ncnn::BORDER_REPLICATE, 0.f);
    
    ncnn::Mat in2_pad(w_pad, h_pad, 1);
    in2_pad.fill(timestep);
    
    ncnn::Extractor ex = rifeNet.create_extractor();
    ex.input("in0", in0_pad);
    ex.input("in1", in1_pad);
    ex.input("in2", in2_pad);
    
    ncnn::Mat out;
    int extRet = ex.extract("out0", out);
    
    if (extRet != 0 || out.empty()) {
        LOGE("NCNN extraction failed! ret=%d", extRet);
        return false;
    }
    
    ncnn::copy_cut_border(out, outFrame, 0, h_pad - height, 0, w_pad - width);
    
    if (outFrame.empty()) return false;
    
    // Denormalize
    const float denorm_vals[3] = {255.f, 255.f, 255.f};
    outFrame.substract_mean_normalize(0, denorm_vals);
    return true;
}

bool InterpolationController::processFramePairTiled(const ncnn::Mat& in0, const ncnn::Mat& in1, ncnn::Mat& outFrame, float timestep, int tileSize, int overlap) {
    int width = in0.w;
    int height = in0.h;
    outFrame.create(width, height, 3, (size_t)4u, 1);
    
    int stride = tileSize - overlap * 2;
    if (stride <= 0) return false;
    
    for (int y = 0; y < height; y += stride) {
        for (int x = 0; x < width; x += stride) {
            int left = std::max(0, x - overlap);
            int top = std::max(0, y - overlap);
            int right = std::min(width, x + stride + overlap);
            int bottom = std::min(height, y + stride + overlap);
            
            ncnn::Mat tileIn0, tileIn1;
            ncnn::copy_cut_border(in0, tileIn0, top, height - bottom, left, width - right);
            ncnn::copy_cut_border(in1, tileIn1, top, height - bottom, left, width - right);
            
            ncnn::Mat tileOut;
            if (!processFramePairRaw(tileIn0, tileIn1, tileOut, timestep) || tileOut.empty()) {
                LOGE("Tiled processing failed for tile x=%d, y=%d", x, y);
                return false;
            }
            
            // Reconstruct logic: copy valid inner region to outFrame
            // Determine how much of the tile is valid inner region
            int validLeft = (x == 0) ? 0 : overlap;
            int validTop = (y == 0) ? 0 : overlap;
            int validRight = (right == width) ? tileOut.w : tileOut.w - overlap;
            int validBottom = (bottom == height) ? tileOut.h : tileOut.h - overlap;
            
            for (int c = 0; c < 3; c++) {
                float* outPtr = outFrame.channel(c);
                const float* tilePtr = tileOut.channel(c);
                for (int ty = validTop; ty < validBottom; ty++) {
                    int outY = top + ty;
                    for (int tx = validLeft; tx < validRight; tx++) {
                        int outX = left + tx;
                        outPtr[outY * width + outX] = tilePtr[ty * tileOut.w + tx];
                    }
                }
            }
        }
    }
    return true;
}

bool InterpolationController::processFramePair(const uint8_t* frame0, const uint8_t* frame1, uint8_t* outFrame, int width, int height, float timestep) {
    auto start = std::chrono::high_resolution_clock::now();
    
    ncnn::Mat in0 = ncnn::Mat::from_pixels(frame0, ncnn::Mat::PIXEL_RGB, width, height);
    ncnn::Mat in1 = ncnn::Mat::from_pixels(frame1, ncnn::Mat::PIXEL_RGB, width, height);
    ncnn::Mat out;
    
    long availRam = MemoryManager::getAvailableRamMb();
    int resolution = width * height;
    
    // Automatic tile size selection based on resolution and available memory
    // RIFE uses roughly 1GB for 1080p without FP16, but with Vulkan+FP16 it's smaller.
    // However, mobile GPUs can crash on single huge allocations.
    if (resolution > 1920 * 1080 || availRam < 800) {
        LOGD("Using TILED Inference due to high resolution or memory pressure.");
        int tileSize = 512;
        if (availRam > 1500 && resolution <= 2560 * 1440) tileSize = 960;
        
        if (availRam < 400 && resolution >= 3840 * 2160) {
            LOGD("ABORTING: 4K is not practical on this device (Not enough RAM even for tiles).");
            return false;
        }
        
        if (!processFramePairTiled(in0, in1, out, timestep, tileSize, 32)) return false;
    } else {
        if (!processFramePairRaw(in0, in1, out, timestep)) return false;
    }
    
    if (out.empty()) return false;
    
    out.to_pixels(outFrame, ncnn::Mat::PIXEL_RGB);
    
    auto end = std::chrono::high_resolution_clock::now();
    long inferTime = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
    
    totalProcessingTimeMs += inferTime;
    framesProcessed++;
    
    return true;
}

std::string InterpolationController::getProcessingStats() {
    std::stringstream ss;
    ss << "Backend: " << (useVulkan ? "Vulkan GPU" : "CPU Fallback") << "\n";
    ss << "Frames Interpolated: " << framesProcessed << "\n";
    ss << "Total Inference Time: " << totalProcessingTimeMs << " ms\n";
    if (framesProcessed > 0) {
        ss << "Avg Time per Frame: " << (totalProcessingTimeMs / framesProcessed) << " ms\n";
    }
    return ss.str();
}

void InterpolationController::release() {
    rifeNet.clear();
    isInitialized = false;
}
