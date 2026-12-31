cmake_minimum_required(VERSION 3.21)
project(QuirewiseVisionCConsumer LANGUAGES C)

find_package(QuirewiseVision 0.1 CONFIG REQUIRED)

add_executable(vision_c_consumer main.c)
target_compile_features(vision_c_consumer PRIVATE c_std_11)
target_link_libraries(vision_c_consumer PRIVATE Quirewise::Vision)
