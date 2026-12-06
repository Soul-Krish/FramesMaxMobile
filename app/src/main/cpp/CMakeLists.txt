cmake_minimum_required(VERSION 3.22.1)
project("framesmax_engine")

# Add C++ sources
add_library(framesmax_engine SHARED
        engine_jni.cpp
        interpolation_controller.cpp
        gpu_backend.cpp
        rife_model.cpp
        video_decoder.cpp
        video_processor.cpp
        memory_manager.cpp)

# Find Android libraries
find_library(log-lib log)
find_library(mediandk-lib mediandk)

# Add ncnn
set(ncnn_DIR ${CMAKE_SOURCE_DIR}/ncnn-20231027-android-vulkan/${ANDROID_ABI}/lib/cmake/ncnn)
find_package(ncnn REQUIRED)

# Link libraries
target_link_libraries(framesmax_engine
        ${log-lib}
        ${mediandk-lib}
        ncnn)
