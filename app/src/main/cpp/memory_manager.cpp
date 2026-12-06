#include "memory_manager.h"
#include <fstream>
#include <sstream>
#include <unistd.h>
#include <android/log.h>

#define LOG_TAG "FramesMax_Memory"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

static long parseMeminfoValue(const std::string& line) {
    long val = 0;
    std::stringstream ss(line);
    std::string key;
    ss >> key >> val;
    return val / 1024; // KB to MB
}

long MemoryManager::getAvailableRamMb() {
    std::ifstream file("/proc/meminfo");
    std::string line;
    long memAvailable = -1;
    long memFree = -1;
    long cached = -1;
    
    while (std::getline(file, line)) {
        if (line.find("MemAvailable:") == 0) memAvailable = parseMeminfoValue(line);
        else if (line.find("MemFree:") == 0) memFree = parseMeminfoValue(line);
        else if (line.find("Cached:") == 0) cached = parseMeminfoValue(line);
    }
    
    if (memAvailable > 0) return memAvailable;
    if (memFree >= 0 && cached >= 0) return memFree + cached;
    return -1;
}

long MemoryManager::getTotalRamMb() {
    std::ifstream file("/proc/meminfo");
    std::string line;
    while (std::getline(file, line)) {
        if (line.find("MemTotal:") == 0) {
            return parseMeminfoValue(line);
        }
    }
    return -1;
}

bool MemoryManager::isMemoryCritical() {
    long avail = getAvailableRamMb();
    if (avail < 0) return false;
    
    if (avail < 250) { // Less than 250MB
        LOGD("CRITICAL MEMORY PRESSURE: Only %ld MB available!", avail);
        return true;
    }
    return false;
}

bool MemoryManager::isMemoryLow() {
    long avail = getAvailableRamMb();
    if (avail < 0) return false;
    
    if (avail < 500) {
        LOGD("LOW MEMORY WARNING: Only %ld MB available", avail);
        return true;
    }
    return false;
}

std::string MemoryManager::getDiagnostics() {
    std::stringstream ss;
    long total = getTotalRamMb();
    long avail = getAvailableRamMb();
    ss << "Total RAM: " << total << " MB\n";
    ss << "Available RAM: " << avail << " MB\n";
    ss << "Memory Pressure: ";
    if (isMemoryCritical()) ss << "CRITICAL\n";
    else if (isMemoryLow()) ss << "HIGH\n";
    else ss << "NORMAL\n";
    return ss.str();
}
