#include "gpu_backend.h"
#include <android/log.h>
#include <dlfcn.h>
#include <string>
#include <sstream>
#include <vulkan/vulkan.h>

#define LOG_TAG "FramesMax_GPU"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

GpuBackend::GpuBackend() {}

void GpuBackend::initializeVulkan() {
    LOGD("GpuBackend Vulkan init stub");
}

std::string GpuBackend::getDiagnostics() {
    std::stringstream ss;
    
    void* libVulkan = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!libVulkan) {
        ss << "Vulkan Support: NO\n";
        ss << "GPU Vendor: Unknown (No Vulkan)\n";
        ss << "GPU Renderer: Unknown (No Vulkan)\n";
        return ss.str();
    }
    
    ss << "Vulkan Support: YES\n";
    
    PFN_vkEnumerateInstanceVersion vkEnumerateInstanceVersion = (PFN_vkEnumerateInstanceVersion)dlsym(libVulkan, "vkEnumerateInstanceVersion");
    PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)dlsym(libVulkan, "vkCreateInstance");
    PFN_vkDestroyInstance vkDestroyInstance = (PFN_vkDestroyInstance)dlsym(libVulkan, "vkDestroyInstance");
    PFN_vkEnumeratePhysicalDevices vkEnumeratePhysicalDevices = (PFN_vkEnumeratePhysicalDevices)dlsym(libVulkan, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties vkGetPhysicalDeviceProperties = (PFN_vkGetPhysicalDeviceProperties)dlsym(libVulkan, "vkGetPhysicalDeviceProperties");
    
    uint32_t apiVersion = VK_MAKE_VERSION(1, 0, 0);
    if (vkEnumerateInstanceVersion) {
        vkEnumerateInstanceVersion(&apiVersion);
    }
    
    ss << "Vulkan Version: " << VK_VERSION_MAJOR(apiVersion) << "." 
       << VK_VERSION_MINOR(apiVersion) << "." << VK_VERSION_PATCH(apiVersion) << "\n";
       
    if (vkCreateInstance && vkDestroyInstance && vkEnumeratePhysicalDevices && vkGetPhysicalDeviceProperties) {
        VkApplicationInfo appInfo = {};
        appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        appInfo.apiVersion = apiVersion;
        
        VkInstanceCreateInfo createInfo = {};
        createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        createInfo.pApplicationInfo = &appInfo;
        
        VkInstance instance = nullptr;
        if (vkCreateInstance(&createInfo, nullptr, &instance) == VK_SUCCESS) {
            uint32_t deviceCount = 0;
            vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
            if (deviceCount > 0) {
                VkPhysicalDevice* devices = new VkPhysicalDevice[deviceCount];
                vkEnumeratePhysicalDevices(instance, &deviceCount, devices);
                
                VkPhysicalDeviceProperties props;
                vkGetPhysicalDeviceProperties(devices[0], &props);
                
                ss << "GPU Vendor ID: " << props.vendorID << "\n";
                ss << "GPU Renderer: " << props.deviceName << "\n";
                
                delete[] devices;
            } else {
                ss << "GPU Vendor: Unknown\n";
                ss << "GPU Renderer: Unknown (No devices found)\n";
            }
            vkDestroyInstance(instance, nullptr);
        } else {
            ss << "GPU Vendor: Unknown (Instance creation failed)\n";
            ss << "GPU Renderer: Unknown\n";
        }
    }
    
    dlclose(libVulkan);
    return ss.str();
}
