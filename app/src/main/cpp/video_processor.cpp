#include "video_processor.h"
#include "video_decoder.h"
#include "interpolation_controller.h"
#include <media/NdkMediaMuxer.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <android/log.h>
#include <unistd.h>
#include <cmath>
#include <vector>
#include "memory_manager.h"

#define LOG_TAG "FramesMax_Processor"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

VideoProcessor::VideoProcessor() {}
VideoProcessor::~VideoProcessor() {}

void VideoProcessor::setProgressCallback(std::function<void(float)> callback) {
    progressCallback = callback;
}

void VideoProcessor::cancelProcessing() {
    cancelFlag = true;
}

// Simple color conversions for testing
void VideoProcessor::nv12_to_rgb(const uint8_t* yuv, uint8_t* rgb, int width, int height) {
    int frameSize = width * height;
    for (int j = 0; j < height; ++j) {
        for (int i = 0; i < width; ++i) {
            int y = yuv[j * width + i];
            int u = yuv[frameSize + (j / 2) * width + (i & ~1)];
            int v = yuv[frameSize + (j / 2) * width + (i & ~1) + 1];
            
            y = y - 16;
            u = u - 128;
            v = v - 128;
            
            int r = (298 * y + 409 * v + 128) >> 8;
            int g = (298 * y - 100 * u - 208 * v + 128) >> 8;
            int b = (298 * y + 516 * u + 128) >> 8;
            
            int idx = (j * width + i) * 3;
            rgb[idx] = (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
            rgb[idx+1] = (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
            rgb[idx+2] = (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
        }
    }
}

void VideoProcessor::rgb_to_nv12(const uint8_t* rgb, uint8_t* nv12, int width, int height) {
    int frameSize = width * height;
    int yIndex = 0;
    int uvIndex = frameSize;
    for (int j = 0; j < height; j++) {
        for (int i = 0; i < width; i++) {
            int rgbIndex = (j * width + i) * 3;
            int r = rgb[rgbIndex];
            int g = rgb[rgbIndex + 1];
            int b = rgb[rgbIndex + 2];
            int y = ( (  66 * r + 129 * g +  25 * b + 128) >> 8) +  16;
            int u = ( ( -38 * r -  74 * g + 112 * b + 128) >> 8) + 128;
            int v = ( ( 112 * r -  94 * g -  18 * b + 128) >> 8) + 128;
            nv12[yIndex++] = (uint8_t)(y < 0 ? 0 : (y > 255 ? 255 : y));
            if (j % 2 == 0 && i % 2 == 0) {
                nv12[uvIndex++] = (uint8_t)(u < 0 ? 0 : (u > 255 ? 255 : u));
                nv12[uvIndex++] = (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
            }
        }
    }
}

bool VideoProcessor::isSceneChange(const uint8_t* frameA, const uint8_t* frameB, int width, int height, float threshold) {
    long totalDiff = 0;
    int samples = 0;
    
    // Sample every 4th pixel to save CPU time
    int pixels = width * height;
    for (int i = 0; i < pixels; i += 4) {
        int idx = i * 3;
        totalDiff += std::abs(frameA[idx] - frameB[idx]) + 
                     std::abs(frameA[idx+1] - frameB[idx+1]) + 
                     std::abs(frameA[idx+2] - frameB[idx+2]);
        samples += 3;
    }
    
    float meanDiff = (float)totalDiff / samples;
    return meanDiff > threshold;
}

// ── AI resolution cap ──────────────────────────────────────────────────────
// The rife.Warp layer runs on CPU - processing 4K is ~4x slower than 1080p.
// We downscale frames to ≤1080p for AI, then upscale the AI result back to
// the original resolution so the encoder still outputs at full quality.
static constexpr int MAX_AI_WIDTH  = 1920;
static constexpr int MAX_AI_HEIGHT = 1080;

static void scale_rgb(const uint8_t* src, int sw, int sh,
                       uint8_t*       dst, int dw, int dh) {
    const float xs = (float)sw / dw;
    const float ys = (float)sh / dh;
    for (int dy = 0; dy < dh; dy++) {
        float fy = (dy + 0.5f) * ys - 0.5f;
        int y0 = std::max(0, std::min((int)fy,     sh - 1));
        int y1 = std::max(0, std::min((int)fy + 1, sh - 1));
        float wy = fy - (float)(int)fy;
        for (int dx = 0; dx < dw; dx++) {
            float fx = (dx + 0.5f) * xs - 0.5f;
            int x0 = std::max(0, std::min((int)fx,     sw - 1));
            int x1 = std::max(0, std::min((int)fx + 1, sw - 1));
            float wx = fx - (float)(int)fx;
            for (int c = 0; c < 3; c++) {
                float v = src[(y0*sw+x0)*3+c]*(1.f-wx)*(1.f-wy)
                        + src[(y0*sw+x1)*3+c]*      wx *(1.f-wy)
                        + src[(y1*sw+x0)*3+c]*(1.f-wx)*      wy
                        + src[(y1*sw+x1)*3+c]*      wx *      wy;
                dst[(dy*dw+dx)*3+c] = (uint8_t)std::max(0.f, std::min(255.f, v));
            }
        }
    }
}

bool VideoProcessor::processVideo(int inputFd, int outputFd, const std::string& modelAssetPath, AAssetManager* assetManager, int scaleFactor) {
    LOGD("Starting %dx Video Processing...", scaleFactor);
    
    // 1. Initialize Engine
    InterpolationController engine;
    engine.initialize();
    if (!engine.loadModel(assetManager, modelAssetPath)) {
        LOGE("Failed to load AI model");
        return false;
    }
    
    // 2. Decode properties
    // We create an extractor directly here to grab tracks
    AMediaExtractor* extractor = AMediaExtractor_new();
    AMediaExtractor_setDataSourceFd(extractor, inputFd, 0, 0x7ffffffffffffffL);
    
    int numTracks = AMediaExtractor_getTrackCount(extractor);
    int videoTrack = -1;
    int audioTrack = -1;
    AMediaFormat* videoFormat = nullptr;
    AMediaFormat* audioFormat = nullptr;
    
    for (int i = 0; i < numTracks; i++) {
        AMediaFormat* format = AMediaExtractor_getTrackFormat(extractor, i);
        const char* mime;
        if (AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &mime)) {
            if (!strncmp(mime, "video/", 6) && videoTrack == -1) {
                videoTrack = i;
                videoFormat = format;
            } else if (!strncmp(mime, "audio/", 6) && audioTrack == -1) {
                audioTrack = i;
                audioFormat = format;
            } else {
                AMediaFormat_delete(format);
            }
        } else {
            AMediaFormat_delete(format);
        }
    }
    
    if (videoTrack == -1) {
        LOGE("No video track found");
        return false;
    }
    
    int32_t width = 0, height = 0, fps = 30;
    int64_t durationUs = 0;
    AMediaFormat_getInt32(videoFormat, AMEDIAFORMAT_KEY_WIDTH, &width);
    AMediaFormat_getInt32(videoFormat, AMEDIAFORMAT_KEY_HEIGHT, &height);
    AMediaFormat_getInt32(videoFormat, AMEDIAFORMAT_KEY_FRAME_RATE, &fps);
    AMediaFormat_getInt64(videoFormat, AMEDIAFORMAT_KEY_DURATION, &durationUs);
    
    if (fps <= 0) fps = 30;
    if (scaleFactor != 2 && scaleFactor != 3) scaleFactor = 2; // Default to 2 if invalid
    int32_t outFps = fps * scaleFactor;
    LOGD("Video Profile: %dx%d @ %d FPS -> %d FPS", width, height, fps, outFps);
    
    // 3. Setup Muxer
    AMediaMuxer* muxer = AMediaMuxer_new(outputFd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
    
    // 4. Setup Encoder
    AMediaCodec* encoder = AMediaCodec_createEncoderByType("video/avc");
    if (!encoder) {
        LOGE("Failed to create encoder");
        return false;
    }
    AMediaFormat* outVideoFormat = AMediaFormat_new();
    AMediaFormat_setString(outVideoFormat, AMEDIAFORMAT_KEY_MIME, "video/avc");
    AMediaFormat_setInt32(outVideoFormat, AMEDIAFORMAT_KEY_WIDTH, width);
    AMediaFormat_setInt32(outVideoFormat, AMEDIAFORMAT_KEY_HEIGHT, height);
    AMediaFormat_setInt32(outVideoFormat, AMEDIAFORMAT_KEY_COLOR_FORMAT, 21); // COLOR_FormatYUV420SemiPlanar
    AMediaFormat_setInt32(outVideoFormat, AMEDIAFORMAT_KEY_BIT_RATE, 10000000); // 10 Mbps
    AMediaFormat_setInt32(outVideoFormat, AMEDIAFORMAT_KEY_FRAME_RATE, outFps);
    AMediaFormat_setInt32(outVideoFormat, AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1);
    
    if (AMediaCodec_configure(encoder, outVideoFormat, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK) {
        LOGE("Failed to configure encoder (Resolution/FPS might exceed hardware limits)");
        return false;
    }
    AMediaCodec_start(encoder);
    
    // 5. Setup Decoder
    AMediaExtractor_selectTrack(extractor, videoTrack);
    const char* inMime = "video/avc";
    AMediaFormat_getString(videoFormat, AMEDIAFORMAT_KEY_MIME, &inMime);
    
    AMediaCodec* decoder = AMediaCodec_createDecoderByType(inMime);
    if (!decoder) {
        LOGE("Failed to create decoder for mime %s", inMime);
        return false;
    }
    
    AMediaFormat_setInt32(videoFormat, AMEDIAFORMAT_KEY_COLOR_FORMAT, 21); // Force NV12 output for our RGB converter
    AMediaCodec_configure(decoder, videoFormat, nullptr, nullptr, 0);
    AMediaCodec_start(decoder);
    
    // Muxing tracks
    ssize_t videoMuxerTrackId = -1;
    ssize_t audioMuxerTrackId = -1;
    if (audioTrack != -1 && audioFormat != nullptr) {
        audioMuxerTrackId = AMediaMuxer_addTrack(muxer, audioFormat);
    }
    
    bool muxerStarted = false;
    
    // Processing Loop State
    bool sawInputEOS = false;
    bool sawOutputEOS = false;
    bool sawEncoderEOS = false;
    
    std::vector<uint8_t> frameABgr(width * height * 3);
    std::vector<uint8_t> frameBBgr(width * height * 3);
    std::vector<uint8_t> genBgr(width * height * 3);
    std::vector<uint8_t> nv12Buffer(width * height * 3 / 2);
    
    // Compute AI working resolution (cap at 1080p to keep inference fast)
    float scaleRatio = 1.0f;
    int aiW = width, aiH = height;
    if (width > MAX_AI_WIDTH || height > MAX_AI_HEIGHT) {
        float rw = (float)MAX_AI_WIDTH  / width;
        float rh = (float)MAX_AI_HEIGHT / height;
        scaleRatio = std::min(rw, rh);
        aiW = (int)(width  * scaleRatio) & ~1; // keep even
        aiH = (int)(height * scaleRatio) & ~1;
        LOGD("4K detected (%dx%d). AI will run at %dx%d (%.2fx scale) for speed.", width, height, aiW, aiH, scaleRatio);
    }
    bool needsScale = (aiW != width || aiH != height);
    std::vector<uint8_t> aiFrameA(aiW * aiH * 3);
    std::vector<uint8_t> aiFrameB(aiW * aiH * 3);
    std::vector<uint8_t> aiGen(aiW * aiH * 3);
    
    int decodedFrameCount = 0;
    int64_t lastPts = 0;
    int64_t frameDeltaUs = 1000000 / fps;
    
    cancelFlag = false;
    
    while (!sawEncoderEOS) {
        if (cancelFlag) {
            LOGD("ABORTING: User cancelled processing.");
            break;
        }
        
        // Decode logic
        if (!sawOutputEOS) {
            // Strict Memory Check before reading next frame
            if (MemoryManager::isMemoryLow()) {
                LOGD("ABORTING: Low memory detected! Video processing stopped safely.");
                break;
            }
            if (!sawInputEOS) {
                ssize_t inIdx = AMediaCodec_dequeueInputBuffer(decoder, 5000);
                if (inIdx >= 0) {
                    size_t bufSize;
                    uint8_t* buf = AMediaCodec_getInputBuffer(decoder, inIdx, &bufSize);
                    ssize_t sampleSize = AMediaExtractor_readSampleData(extractor, buf, bufSize);
                    if (sampleSize < 0) {
                        AMediaCodec_queueInputBuffer(decoder, inIdx, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                        sawInputEOS = true;
                    } else {
                        int64_t pts = AMediaExtractor_getSampleTime(extractor);
                        AMediaCodec_queueInputBuffer(decoder, inIdx, 0, sampleSize, pts, 0);
                        AMediaExtractor_advance(extractor);
                    }
                }
            }
            
            AMediaCodecBufferInfo info;
            ssize_t outIdx = AMediaCodec_dequeueOutputBuffer(decoder, &info, 5000);
            if (outIdx >= 0) {
                if (info.size > 0) {
                    size_t bufSize;
                    uint8_t* buf = AMediaCodec_getOutputBuffer(decoder, outIdx, &bufSize);
                    
                    // We need exactly 2 frames to interpolate.
                    if (buf == nullptr || info.size < width * height * 3 / 2) {
                        LOGE("Decoder returned invalid buffer! (null or too small)");
                        break;
                    }
                    
                    if (decodedFrameCount == 0) {
                        nv12_to_rgb(buf, frameABgr.data(), width, height);
                        lastPts = info.presentationTimeUs;
                        
                        // Push Frame A to encoder
                        ssize_t encInIdx = -1;
                        while(encInIdx < 0) encInIdx = AMediaCodec_dequeueInputBuffer(encoder, 5000);
                        size_t encBufSize;
                        uint8_t* encBuf = AMediaCodec_getInputBuffer(encoder, encInIdx, &encBufSize);
                        
                        if (encBuf != nullptr && encBufSize >= width * height * 3 / 2) {
                            rgb_to_nv12(frameABgr.data(), encBuf, width, height);
                            AMediaCodec_queueInputBuffer(encoder, encInIdx, 0, width * height * 3 / 2, lastPts, 0);
                        } else {
                            LOGE("Encoder input buffer invalid!");
                            break;
                        }
                        
                    } else {
                        nv12_to_rgb(buf, frameBBgr.data(), width, height);
                        int64_t currPts = info.presentationTimeUs;
                        
                        // Downscale to AI resolution if needed
                        const uint8_t* aiA = frameABgr.data();
                        const uint8_t* aiB = frameBBgr.data();
                        if (needsScale) {
                            scale_rgb(frameABgr.data(), width, height, aiFrameA.data(), aiW, aiH);
                            scale_rgb(frameBBgr.data(), width, height, aiFrameB.data(), aiW, aiH);
                            aiA = aiFrameA.data();
                            aiB = aiFrameB.data();
                        }
                        
                        bool isCut = isSceneChange(aiA, aiB, aiW, aiH, 30.0f);
                        if (isCut) LOGD("Hard scene cut detected at PTS: %ld us", currPts);
                        
                        // Interpolate!
                        if (scaleFactor == 2) {
                            if (isCut) {
                                memcpy(genBgr.data(), frameABgr.data(), width * height * 3);
                            } else {
                                uint8_t* aiOut = needsScale ? aiGen.data() : genBgr.data();
                                if (!engine.processFramePair(aiA, aiB, aiOut, aiW, aiH, 0.5f)) {
                                    LOGD("ABORTING: engine.processFramePair failed.");
                                    break;
                                }
                                if (needsScale) scale_rgb(aiGen.data(), aiW, aiH, genBgr.data(), width, height);
                            }
                            int64_t genPts = lastPts + (currPts - lastPts) / 2;
                            
                            // Push Gen to encoder
                            ssize_t encInIdx = -1;
                            while(encInIdx < 0) encInIdx = AMediaCodec_dequeueInputBuffer(encoder, 5000);
                            size_t encBufSize;
                            uint8_t* encBuf = AMediaCodec_getInputBuffer(encoder, encInIdx, &encBufSize);
                            
                            if (encBuf != nullptr && encBufSize >= width * height * 3 / 2) {
                                rgb_to_nv12(genBgr.data(), encBuf, width, height);
                                AMediaCodec_queueInputBuffer(encoder, encInIdx, 0, width * height * 3 / 2, genPts, 0);
                            } else {
                                LOGE("Encoder input buffer invalid!");
                                break;
                            }
                        } else if (scaleFactor == 3) {
                            // First intermediate frame at 1/3 (t = 0.333f)
                            if (isCut) {
                                memcpy(genBgr.data(), frameABgr.data(), width * height * 3);
                            } else {
                                uint8_t* aiOut = needsScale ? aiGen.data() : genBgr.data();
                                if (!engine.processFramePair(aiA, aiB, aiOut, aiW, aiH, 0.333f)) {
                                    LOGD("ABORTING: engine.processFramePair failed.");
                                    break;
                                }
                                if (needsScale) scale_rgb(aiGen.data(), aiW, aiH, genBgr.data(), width, height);
                            }
                            int64_t gen1Pts = lastPts + (currPts - lastPts) / 3;
                            
                            ssize_t encInIdx = -1;
                            while(encInIdx < 0) encInIdx = AMediaCodec_dequeueInputBuffer(encoder, 5000);
                            size_t encBufSize;
                            uint8_t* encBuf = AMediaCodec_getInputBuffer(encoder, encInIdx, &encBufSize);
                            
                            if (encBuf != nullptr && encBufSize >= width * height * 3 / 2) {
                                rgb_to_nv12(genBgr.data(), encBuf, width, height);
                                AMediaCodec_queueInputBuffer(encoder, encInIdx, 0, width * height * 3 / 2, gen1Pts, 0);
                            } else {
                                LOGE("Encoder input buffer invalid!");
                                break;
                            }
                            
                            // Second intermediate frame at 2/3 (t = 0.667f)
                            if (isCut) {
                                memcpy(genBgr.data(), frameBBgr.data(), width * height * 3);
                            } else {
                                uint8_t* aiOut = needsScale ? aiGen.data() : genBgr.data();
                                if (!engine.processFramePair(aiA, aiB, aiOut, aiW, aiH, 0.667f)) {
                                    LOGD("ABORTING: engine.processFramePair failed.");
                                    break;
                                }
                                if (needsScale) scale_rgb(aiGen.data(), aiW, aiH, genBgr.data(), width, height);
                            }
                            int64_t gen2Pts = lastPts + 2 * (currPts - lastPts) / 3;
                            
                            encInIdx = -1;
                            while(encInIdx < 0) encInIdx = AMediaCodec_dequeueInputBuffer(encoder, 5000);
                            encBuf = AMediaCodec_getInputBuffer(encoder, encInIdx, &encBufSize);
                            
                            if (encBuf != nullptr && encBufSize >= width * height * 3 / 2) {
                                rgb_to_nv12(genBgr.data(), encBuf, width, height);
                                AMediaCodec_queueInputBuffer(encoder, encInIdx, 0, width * height * 3 / 2, gen2Pts, 0);
                            } else {
                                LOGE("Encoder input buffer invalid!");
                                break;
                            }
                        }
                        
                        // Push Frame B to encoder
                        ssize_t encInIdx = -1;
                        while(encInIdx < 0) encInIdx = AMediaCodec_dequeueInputBuffer(encoder, 5000);
                        size_t encBufSize;
                        uint8_t* encBuf = AMediaCodec_getInputBuffer(encoder, encInIdx, &encBufSize);
                        
                        if (encBuf != nullptr && encBufSize >= width * height * 3 / 2) {
                            rgb_to_nv12(frameBBgr.data(), encBuf, width, height);
                            AMediaCodec_queueInputBuffer(encoder, encInIdx, 0, width * height * 3 / 2, currPts, 0);
                        } else {
                            LOGE("Encoder input buffer invalid!");
                            break;
                        }
                        
                        frameABgr = frameBBgr;
                        lastPts = currPts;
                        
                        if (progressCallback && durationUs > 0) {
                            progressCallback((float)currPts / durationUs);
                        }
                    }
                    decodedFrameCount++;
                }
                
                if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) {
                    sawOutputEOS = true;
                    // Signal EOS to encoder
                    ssize_t encInIdx = -1;
                    while(encInIdx < 0) encInIdx = AMediaCodec_dequeueInputBuffer(encoder, 5000);
                    AMediaCodec_queueInputBuffer(encoder, encInIdx, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                }
                AMediaCodec_releaseOutputBuffer(decoder, outIdx, false);
            }
        }
        
        // Encoder read loop (drain all available output buffers)
        while (true) {
            AMediaCodecBufferInfo encInfo;
            ssize_t encOutIdx = AMediaCodec_dequeueOutputBuffer(encoder, &encInfo, 0);
            
            if (encOutIdx == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
                break; // No more output buffers available right now
            } else if (encOutIdx == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
                AMediaFormat* fmt = AMediaCodec_getOutputFormat(encoder);
                
                // STRICT VERIFICATION: Do not silently change resolution
                int32_t encW = 0, encH = 0;
                AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_WIDTH, &encW);
                AMediaFormat_getInt32(fmt, AMEDIAFORMAT_KEY_HEIGHT, &encH);
                
                if (encW != width || encH != height) {
                    LOGE("ENCODER ERROR: Hardware encoder silently resized %dx%d to %dx%d! Aborting.", width, height, encW, encH);
                    AMediaFormat_delete(fmt);
                    cancelFlag = true;
                    break;
                }
                
                videoMuxerTrackId = AMediaMuxer_addTrack(muxer, fmt);
                AMediaMuxer_start(muxer);
                muxerStarted = true;
                AMediaFormat_delete(fmt);
            } else if (encOutIdx >= 0) {
                if (encInfo.size > 0 && muxerStarted) {
                    size_t bufSize;
                    uint8_t* buf = AMediaCodec_getOutputBuffer(encoder, encOutIdx, &bufSize);
                    if (buf != nullptr) {
                        AMediaMuxer_writeSampleData(muxer, videoMuxerTrackId, buf, &encInfo);
                    }
                }
                if (encInfo.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) {
                    sawEncoderEOS = true;
                }
                AMediaCodec_releaseOutputBuffer(encoder, encOutIdx, false);
            }
        }
    }
    
    // Copy Audio
    if (audioTrack != -1 && muxerStarted) {
        AMediaExtractor_selectTrack(extractor, audioTrack);
        AMediaExtractor_unselectTrack(extractor, videoTrack);
        AMediaExtractor_seekTo(extractor, 0, AMEDIAEXTRACTOR_SEEK_CLOSEST_SYNC);
        
        std::vector<uint8_t> audioBuf(1024 * 1024);
        while (true) {
            ssize_t sampleSize = AMediaExtractor_readSampleData(extractor, audioBuf.data(), audioBuf.size());
            if (sampleSize < 0) break;
            
            AMediaCodecBufferInfo aInfo;
            aInfo.offset = 0;
            aInfo.size = sampleSize;
            aInfo.presentationTimeUs = AMediaExtractor_getSampleTime(extractor);
            aInfo.flags = AMediaExtractor_getSampleFlags(extractor);
            
            AMediaMuxer_writeSampleData(muxer, audioMuxerTrackId, audioBuf.data(), &aInfo);
            AMediaExtractor_advance(extractor);
        }
    }
    
    // Cleanup
    AMediaCodec_stop(encoder);
    AMediaCodec_delete(encoder);
    AMediaCodec_stop(decoder);
    AMediaCodec_delete(decoder);
    AMediaExtractor_delete(extractor);
    if (muxerStarted) {
        AMediaMuxer_stop(muxer);
    }
    AMediaMuxer_delete(muxer);
    
    LOGD("Video Processing Finished!");
    return true;
}
