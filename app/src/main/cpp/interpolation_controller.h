#pragma once
#include <string>
#include <vector>
#include <net.h>
#include <android/asset_manager.h>

class InterpolationController {
public:
    InterpolationController();
    ~InterpolationController();

    bool initialize();
    bool loadModel(AAssetManager* mgr, const std::string& modelPath);
    void setScaleFactor(float scale);
    std::string getProcessingStats();
    
    bool processFramePair(const uint8_t* frame0, const uint8_t* frame1, uint8_t* outFrame, int width, int height, float timestep = 0.5f);
    
    
    void release();
private:
    bool processFramePairRaw(const ncnn::Mat& in0, const ncnn::Mat& in1, ncnn::Mat& outFrame, float timestep);
    bool processFramePairTiled(const ncnn::Mat& in0, const ncnn::Mat& in1, ncnn::Mat& outFrame, float timestep, int tileSize, int overlap);

private:
    float currentScale = 2.0f;
    int framesProcessed = 0;
    long totalProcessingTimeMs = 0;
    bool isInitialized = false;
    
    ncnn::Net rifeNet;
    bool useVulkan = false;
};
