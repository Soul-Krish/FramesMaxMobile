#include "video_decoder.h"
#include <android/log.h>
#include <unistd.h>

#define LOG_TAG "FramesMax_Decoder"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

VideoDecoder::VideoDecoder() {}

VideoDecoder::~VideoDecoder() {
    close();
}

bool VideoDecoder::open(int fd) {
    extractor = AMediaExtractor_new();
    if (AMediaExtractor_setDataSourceFd(extractor, fd, 0, 0x7ffffffffffffffL) != AMEDIA_OK) {
        LOGE("Failed to set data source on extractor");
        ::close(fd);
        return false;
    }
    
    int numTracks = AMediaExtractor_getTrackCount(extractor);
    for (int i = 0; i < numTracks; i++) {
        AMediaFormat* format = AMediaExtractor_getTrackFormat(extractor, i);
        const char* mime;
        if (AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &mime)) {
            if (!strncmp(mime, "video/", 6)) {
                if (videoTrackIndex == -1) {
                    videoTrackIndex = i;
                    info.codec = mime;
                    AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_WIDTH, &info.width);
                    AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_HEIGHT, &info.height);
                    
                    int32_t colorFormat = 0;
                    if (AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_COLOR_FORMAT, &colorFormat)) {
                        info.pixelFormat = colorFormat;
                    }
                    
                    int32_t frameRate = 0;
                    if (AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_FRAME_RATE, &frameRate)) {
                        info.fps = frameRate;
                    }
                    
                    int64_t duration = 0;
                    if (AMediaFormat_getInt64(format, AMEDIAFORMAT_KEY_DURATION, &duration)) {
                        info.durationUs = duration;
                    }
                }
            } else if (!strncmp(mime, "audio/", 6)) {
                info.hasAudio = true;
            }
        }
        AMediaFormat_delete(format);
    }
    
    if (videoTrackIndex == -1) {
        LOGE("No video track found");
        ::close(fd);
        return false;
    }
    
    AMediaExtractor_selectTrack(extractor, videoTrackIndex);
    
    ::close(fd); // AMediaExtractor dups the FD internally, so we close ours.
    return initDecoder();
}

bool VideoDecoder::initDecoder() {
    AMediaFormat* format = AMediaExtractor_getTrackFormat(extractor, videoTrackIndex);
    const char* mime;
    AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &mime);
    
    decoder = AMediaCodec_createDecoderByType(mime);
    if (!decoder) {
        LOGE("Failed to create decoder for %s", mime);
        AMediaFormat_delete(format);
        return false;
    }
    
    // We do NOT configure a surface here, we want byte buffers containing the YUV data
    // to strictly preserve frames without unnecessary OS color conversions.
    if (AMediaCodec_configure(decoder, format, nullptr, nullptr, 0) != AMEDIA_OK) {
        LOGE("Failed to configure decoder");
        AMediaFormat_delete(format);
        return false;
    }
    
    if (AMediaCodec_start(decoder) != AMEDIA_OK) {
        LOGE("Failed to start decoder");
        AMediaFormat_delete(format);
        return false;
    }
    
    AMediaFormat_delete(format);
    return true;
}

VideoInfo VideoDecoder::getInfo() {
    return info;
}

bool VideoDecoder::decodeTest(std::function<void(int, long, int, int)> callback) {
    if (!decoder) return false;
    
    bool sawInputEOS = false;
    bool sawOutputEOS = false;
    int frameCount = 0;
    
    // Process frames sequentially without loading the full video into RAM.
    while (!sawOutputEOS) {
        if (!sawInputEOS) {
            ssize_t inputBufIndex = AMediaCodec_dequeueInputBuffer(decoder, 10000);
            if (inputBufIndex >= 0) {
                size_t bufSize;
                uint8_t* buf = AMediaCodec_getInputBuffer(decoder, inputBufIndex, &bufSize);
                ssize_t sampleSize = AMediaExtractor_readSampleData(extractor, buf, bufSize);
                
                if (sampleSize < 0) {
                    AMediaCodec_queueInputBuffer(decoder, inputBufIndex, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    sawInputEOS = true;
                } else {
                    int64_t presentationTimeUs = AMediaExtractor_getSampleTime(extractor);
                    AMediaCodec_queueInputBuffer(decoder, inputBufIndex, 0, sampleSize, presentationTimeUs, 0);
                    AMediaExtractor_advance(extractor);
                }
            }
        }
        
        AMediaCodecBufferInfo bufferInfo;
        ssize_t outputBufIndex = AMediaCodec_dequeueOutputBuffer(decoder, &bufferInfo, 10000);
        
        if (outputBufIndex >= 0) {
            if (bufferInfo.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) {
                sawOutputEOS = true;
            }
            
            if (bufferInfo.size > 0) {
                frameCount++;
                if (callback) {
                    AMediaFormat* outputFormat = AMediaCodec_getOutputFormat(decoder);
                    int32_t width, height;
                    AMediaFormat_getInt32(outputFormat, AMEDIAFORMAT_KEY_WIDTH, &width);
                    AMediaFormat_getInt32(outputFormat, AMEDIAFORMAT_KEY_HEIGHT, &height);
                    callback(frameCount, bufferInfo.presentationTimeUs, width, height);
                    AMediaFormat_delete(outputFormat);
                }
            }
            
            AMediaCodec_releaseOutputBuffer(decoder, outputBufIndex, false);
            
            // Limit test decoding to 30 frames to avoid endless running
            if (frameCount >= 30) {
                LOGD("Developer test: stop after 30 frames");
                break;
            }
        } else if (outputBufIndex == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            LOGD("Output format changed");
        }
    }
    
    return true;
}

void VideoDecoder::close() {
    if (decoder) {
        AMediaCodec_stop(decoder);
        AMediaCodec_delete(decoder);
        decoder = nullptr;
    }
    if (extractor) {
        AMediaExtractor_delete(extractor);
        extractor = nullptr;
    }
}
