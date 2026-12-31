cmake_minimum_required(VERSION 3.21)
project(QuirewiseVisionCppConsumer LANGUAGES CXX)

find_package(QuirewiseVision 0.1 CONFIG REQUIRED)

add_executable(vision_cpp_consumer main.cpp)
target_compile_features(vision_cpp_consumer PRIVATE cxx_std_17)
target_link_libraries(vision_cpp_consumer PRIVATE Quirewise::Vision)
