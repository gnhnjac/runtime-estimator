cmake_minimum_required(VERSION 3.15)
project(RuntimeEstimator C)

set(CMAKE_C_STANDARD 11)

# Ensure MSVC uses the dynamic CRT (/MD) to match Clang's default runtime configuration
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")

# Compile RuntimeTracker static library
add_library(RuntimeTracker STATIC src/RuntimeTracker.c src/RuntimeTracker.h)
target_include_directories(RuntimeTracker PUBLIC src)
