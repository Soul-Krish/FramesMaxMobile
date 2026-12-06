#pragma once
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <string>
#include <functional>

struct VideoInfo {
    int width = 0;
    int height = 0;
    float fps = 0.0f;
    long durationUs = 0;
    std::string codec = "";
    int pixelFormat = 0;
    bool hasAudio = false;
};

class VideoDecoder {
public:
    VideoDecoder();
    ~VideoDecoder();

    bool open(int fd);
    VideoInfo getInfo();
    bool decodeTest(std::function<void(int frameNumber, long timestampUs, int width, int height)> callback);
    void close();

private:
    AMediaExtractor* extractor = nullptr;
    AMediaCodec* decoder = nullptr;
    int videoTrackIndex = -1;
    VideoInfo info;
    
    bool initDecoder();
};
