#pragma once
#include <string>
#include <functional>
#include <atomic>

class VideoProcessor {
public:
    VideoProcessor();
    ~VideoProcessor();

    // Set a callback to report progress (0.0 to 1.0)
    void setProgressCallback(std::function<void(float)> callback);
    
    // Process the video using the provided input and output paths (scaleFactor: 2 or 3)
    bool processVideo(int inputFd, int outputFd, const std::string& modelAssetPath, class AAssetManager* assetManager, int scaleFactor = 2);

    // Cancel ongoing processing
    void cancelProcessing();

private:
    std::atomic<bool> cancelFlag{false};
    std::function<void(float)> progressCallback;
    
    void nv12_to_rgb(const uint8_t* yuv, uint8_t* rgb, int width, int height);
    void rgb_to_nv12(const uint8_t* rgb, uint8_t* yuv, int width, int height);
    bool isSceneChange(const uint8_t* frameA, const uint8_t* frameB, int width, int height, float threshold = 25.0f);
};
