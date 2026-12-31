cmake_minimum_required(VERSION 3.21)
project(QuirewiseImgprocCConsumer LANGUAGES C)

# Installed-package consumer only: no source-tree fallback or extra include
# paths. Quirewise::Imgproc carries the installed header and dependencies.
find_package(QuirewiseImgproc 0.1 CONFIG REQUIRED)

add_executable(imgproc_c_consumer main.c)
target_compile_features(imgproc_c_consumer PRIVATE c_std_11)
target_link_libraries(imgproc_c_consumer PRIVATE Quirewise::Imgproc)
