cmake_minimum_required(VERSION 3.21)
project(QuirewiseVision VERSION 0.1.0 LANGUAGES C CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(QUIREWISE_VISION_BUILD_SHARED "Build quirewise_vision as a shared library" OFF)
option(QUIREWISE_VISION_BUILD_EXAMPLES "Build in-tree example executables" ON)
option(QUIREWISE_VISION_BUILD_BENCH "Build the vision benchmark tool" ON)

if(NOT TARGET Quirewise::Imgproc)
    if(QUIREWISE_IMGPROC_SOURCE_DIR)
        add_subdirectory("${QUIREWISE_IMGPROC_SOURCE_DIR}"
                         "${CMAKE_CURRENT_BINARY_DIR}/quirewise-imgproc")
    else()
        find_package(QuirewiseImgproc 0.1 CONFIG REQUIRED)
    endif()
endif()

set(QWV_LIBRARY_TYPE STATIC)
if(QUIREWISE_VISION_BUILD_SHARED)
    set(QWV_LIBRARY_TYPE SHARED)
endif()

set(QWV_SOURCES
    src/vision_core.c
    src/vision_edges.c
    src/vision_shape.c
    src/vision_doc.c)

add_library(quirewise_vision ${QWV_LIBRARY_TYPE} ${QWV_SOURCES})
add_library(Quirewise::Vision ALIAS quirewise_vision)
set_target_properties(quirewise_vision PROPERTIES
    EXPORT_NAME Vision
    OUTPUT_NAME quirewise_vision
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
target_compile_features(quirewise_vision PUBLIC c_std_11)
target_include_directories(quirewise_vision
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(quirewise_vision PUBLIC Quirewise::Imgproc)
if(QUIREWISE_VISION_BUILD_SHARED)
    target_compile_definitions(quirewise_vision
        PRIVATE QUIREWISE_VISION_BUILDING_SHARED
        PUBLIC QUIREWISE_VISION_SHARED)
    if(NOT WIN32)
        set_target_properties(quirewise_vision PROPERTIES
            C_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON)
    endif()
endif()
if(NOT WIN32 AND NOT MSVC)
    target_link_libraries(quirewise_vision INTERFACE m)
endif()

function(qwv_apply_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow
            -Wstrict-prototypes -Wmissing-prototypes)
    endif()
endfunction()
qwv_apply_warnings(quirewise_vision)

# ------------------------------------------------------------------- install --
install(TARGETS quirewise_vision EXPORT QuirewiseVisionTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT QuirewiseVisionTargets
    NAMESPACE Quirewise::
    FILE QuirewiseVisionTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseVision)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/QuirewiseVisionConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseVisionConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseVision)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseVisionConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseVisionConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseVisionConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseVision)
install(FILES README.md CHANGELOG.md VERSION LICENSE
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-vision)
install(DIRECTORY docs/
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-vision/docs)

# ------------------------------------------------------------------- examples --
if(QUIREWISE_VISION_BUILD_EXAMPLES)
    add_executable(vision_c_consumer examples/c_consumer/main.c)
    target_link_libraries(vision_c_consumer PRIVATE Quirewise::Vision)
    qwv_apply_warnings(vision_c_consumer)
    add_executable(vision_cpp_consumer examples/cpp_consumer/main.cpp)
    target_compile_features(vision_cpp_consumer PRIVATE cxx_std_17)
    target_link_libraries(vision_cpp_consumer PRIVATE Quirewise::Vision)
    if(MSVC)
        target_compile_options(vision_cpp_consumer PRIVATE /W4)
    else()
        target_compile_options(vision_cpp_consumer PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(QUIREWISE_VISION_BUILD_BENCH)
    add_executable(vision_bench tools/vision_bench.c)
    target_link_libraries(vision_bench PRIVATE Quirewise::Vision)
    if(WIN32)
        target_link_libraries(vision_bench PRIVATE psapi)
    endif()
    qwv_apply_warnings(vision_bench)
endif()

# ---------------------------------------------------------------------- tests --
if(BUILD_TESTING)
    function(qwv_test name source)
        add_executable(${name} ${source})
        target_compile_features(${name} PRIVATE c_std_11)
        target_link_libraries(${name} PRIVATE Quirewise::Vision)
        qwv_apply_warnings(${name})
        add_test(NAME ${name} COMMAND ${name})
    endfunction()
    qwv_test(quirewise_vision_core_test tests/test_core.c)
    qwv_test(quirewise_vision_edges_test tests/test_edges.c)
    qwv_test(quirewise_vision_shape_test tests/test_shape.c)
qwv_test(quirewise_vision_doc_test tests/test_doc.c)
	qwv_test(quirewise_vision_region_test tests/test_region.c)
	qwv_test(quirewise_vision_confidence_test tests/test_confidence.c)
endif()
