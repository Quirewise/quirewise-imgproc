cmake_minimum_required(VERSION 3.21)
project(QuirewiseImgprocCppConsumer LANGUAGES CXX)

# Installed-package C++17 consumer only; no source-tree fallback.
find_package(QuirewiseImgproc 0.1 CONFIG REQUIRED)

add_executable(imgproc_cpp_consumer main.cpp)
target_compile_features(imgproc_cpp_consumer PRIVATE cxx_std_17)
target_link_libraries(imgproc_cpp_consumer PRIVATE Quirewise::Imgproc)
