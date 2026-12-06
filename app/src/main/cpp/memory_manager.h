#pragma once

#include <string>

class MemoryManager {
public:
    // Returns available RAM in Megabytes
    static long getAvailableRamMb();
    
    // Returns total RAM in Megabytes
    static long getTotalRamMb();
    
    // Check if the system is under critical memory pressure (< 200MB available)
    static bool isMemoryCritical();
    
    // Check if the system is under moderate memory pressure (< 400MB available)
    static bool isMemoryLow();
    
    // Generate a memory diagnostics string for developers
    static std::string getDiagnostics();
};
