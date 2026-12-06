#pragma once
#include <string>

class GpuBackend {
public:
    GpuBackend();
    void initializeVulkan();
    std::string getDiagnostics();
};
