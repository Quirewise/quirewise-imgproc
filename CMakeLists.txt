cmake_minimum_required(VERSION 3.21)
project(QuirewiseImgproc VERSION 0.1.0 LANGUAGES C CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(QUIREWISE_IMGPROC_BUILD_SHARED "Build quirewise_imgproc as a shared library" OFF)
option(QUIREWISE_IMGPROC_BUILD_EXAMPLES "Build in-tree example executables" ON)
option(QUIREWISE_IMGPROC_BUILD_BENCH "Build the imgproc benchmark tool" ON)

if(NOT TARGET Quirewise::Pixel)
    if(QUIREWISE_PIXEL_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_PIXEL_SOURCE_DIR}"
                         "${CMAKE_CURRENT_BINARY_DIR}/quirewise-pixel")
    else()
        find_package(QuirewisePixel 1.0 CONFIG REQUIRED)
    endif()
endif()
if(NOT TARGET Quirewise::Geometry)
    if(QUIREWISE_GEOMETRY_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_GEOMETRY_SOURCE_DIR}"
                         "${CMAKE_CURRENT_BINARY_DIR}/quirewise-geometry")
    else()
        find_package(QuirewiseGeometry 0.1 CONFIG REQUIRED)
    endif()
endif()
if(NOT TARGET Quirewise::Color)
    if(QUIREWISE_COLOR_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_COLOR_SOURCE_DIR}"
                         "${CMAKE_CURRENT_BINARY_DIR}/quirewise-color")
    else()
        find_package(QuirewiseColor 0.1 CONFIG REQUIRED)
    endif()
endif()

set(QWI_LIBRARY_TYPE STATIC)
if(QUIREWISE_IMGPROC_BUILD_SHARED)
    set(QWI_LIBRARY_TYPE SHARED)
endif()

set(QWI_SOURCES
    src/imgproc_core.c
    src/imgproc_geom.c
    src/imgproc_filter.c
    src/imgproc_enhance.c
    src/imgproc_binary.c
    src/imgproc_composite.c
    src/imgproc_scan.c
    src/imgproc_workspace.c)

add_library(quirewise_imgproc ${QWI_LIBRARY_TYPE} ${QWI_SOURCES})
add_library(Quirewise::Imgproc ALIAS quirewise_imgproc)
set_target_properties(quirewise_imgproc PROPERTIES
    EXPORT_NAME Imgproc
    OUTPUT_NAME quirewise_imgproc
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
target_compile_features(quirewise_imgproc PUBLIC c_std_11)
target_include_directories(quirewise_imgproc
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(quirewise_imgproc PUBLIC
    Quirewise::Pixel
    Quirewise::Geometry
    Quirewise::Color)
if(QUIREWISE_IMGPROC_BUILD_SHARED)
    target_compile_definitions(quirewise_imgproc
        PRIVATE QUIREWISE_IMGPROC_BUILDING_SHARED
        PUBLIC QUIREWISE_IMGPROC_SHARED)
    if(NOT WIN32)
        set_target_properties(quirewise_imgproc PROPERTIES
            C_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON)
    endif()
endif()
if(NOT WIN32 AND NOT MSVC)
    target_link_libraries(quirewise_imgproc INTERFACE m)
endif()

function(qwimg_apply_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow
            -Wstrict-prototypes -Wmissing-prototypes)
    endif()
endfunction()
qwimg_apply_warnings(quirewise_imgproc)

# ------------------------------------------------------------------- install --
install(TARGETS quirewise_imgproc EXPORT QuirewiseImgprocTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT QuirewiseImgprocTargets
    NAMESPACE Quirewise::
    FILE QuirewiseImgprocTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseImgproc)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/QuirewiseImgprocConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseImgprocConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseImgproc)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseImgprocConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseImgprocConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseImgprocConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseImgproc)
install(FILES README.md CHANGELOG.md VERSION LICENSE
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-imgproc)
install(DIRECTORY docs/
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-imgproc/docs)

# ------------------------------------------------------------------- examples --
if(QUIREWISE_IMGPROC_BUILD_EXAMPLES)
    add_executable(imgproc_c_consumer examples/c_consumer/main.c)
    target_link_libraries(imgproc_c_consumer PRIVATE Quirewise::Imgproc)
    qwimg_apply_warnings(imgproc_c_consumer)
    add_executable(imgproc_cpp_consumer examples/cpp_consumer/main.cpp)
    target_compile_features(imgproc_cpp_consumer PRIVATE cxx_std_17)
    target_link_libraries(imgproc_cpp_consumer PRIVATE Quirewise::Imgproc)
    if(MSVC)
        target_compile_options(imgproc_cpp_consumer PRIVATE /W4)
    else()
        target_compile_options(imgproc_cpp_consumer PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(QUIREWISE_IMGPROC_BUILD_BENCH)
    add_executable(imgproc_bench tools/imgproc_bench.c)
    target_link_libraries(imgproc_bench PRIVATE Quirewise::Imgproc)
    if(WIN32)
        target_link_libraries(imgproc_bench PRIVATE psapi)
    endif()
    qwimg_apply_warnings(imgproc_bench)
endif()

# ---------------------------------------------------------------------- tests --
if(BUILD_TESTING)
    function(qwimg_test name source)
        add_executable(${name} ${source})
        target_compile_features(${name} PRIVATE c_std_11)
        target_link_libraries(${name} PRIVATE Quirewise::Imgproc)
        qwimg_apply_warnings(${name})
        add_test(NAME ${name} COMMAND ${name})
    endfunction()
    qwimg_test(quirewise_imgproc_core_test tests/test_core.c)
    qwimg_test(quirewise_imgproc_geom_test tests/test_geom.c)
    qwimg_test(quirewise_imgproc_filter_test tests/test_filter.c)
    qwimg_test(quirewise_imgproc_enhance_test tests/test_enhance.c)
    qwimg_test(quirewise_imgproc_binary_test tests/test_binary.c)
    qwimg_test(quirewise_imgproc_composite_test tests/test_composite.c)
    qwimg_test(quirewise_imgproc_scan_test tests/test_scan.c)
endif()
