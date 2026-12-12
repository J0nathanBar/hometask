# src/CMakeLists.txt

set(CORE_SRC_FILES
    ${CMAKE_SOURCE_DIR}/src/common/logger.cpp
    ${CMAKE_SOURCE_DIR}/src/common/yaml_config.cpp
    ${CMAKE_SOURCE_DIR}/src/tunnel_manager/tunnel_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/packets_generator/logic/random_packet_generation_logic.cpp
    ${CMAKE_SOURCE_DIR}/src/models/packet.cpp
    ${CMAKE_SOURCE_DIR}/src/packets_generator/generator/generator_factory.cpp
    ${CMAKE_SOURCE_DIR}/src/packets_generator/generator/packet_generator.cpp
    ${CMAKE_SOURCE_DIR}/src/packets_generator/manager/packet_generator_manager.cpp
    ${CMAKE_SOURCE_DIR}/src/target_bitrate_helper/const_target_bitrate.cpp
    ${CMAKE_SOURCE_DIR}/src/target_bitrate_helper/random_target_bitrate.cpp
    ${CMAKE_SOURCE_DIR}/src/scheduler/const_target_bitrate_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/scheduler/dispatching_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/scheduler/dynamic_target_bitrate_scheduler.cpp
    ${CMAKE_SOURCE_DIR}/src/scheduler/dynamic_target_selector.cpp
    ${CMAKE_SOURCE_DIR}/src/scheduler/proportional_selector.cpp
    ${CMAKE_SOURCE_DIR}/src/scheduler/round_robin_scheduler.cpp
)

# Stricter warnings for our scheduler sources only (provided sources are untouched).
include(${CMAKE_SOURCE_DIR}/cmake/strict_warnings.cmake)
file(GLOB STRICT_SRC_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/scheduler/*.cpp
     ${CMAKE_SOURCE_DIR}/tools/*.cpp)
apply_strict_warnings(${STRICT_SRC_FILES})

# Create unified core library (all source files)
add_library(core-lib STATIC ${CORE_SRC_FILES})
# Enable trace logs at compile time
target_compile_definitions(core-lib PUBLIC SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE)

target_include_directories(core-lib PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(core-lib PRIVATE yaml-cpp Threads::Threads spdlog::spdlog)

# Main executable
add_executable(interview-scheduler ${CMAKE_SOURCE_DIR}/src/main.cpp)
# Enable trace logs at compile time
target_compile_definitions(interview-scheduler PUBLIC SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE)

target_link_libraries(interview-scheduler PRIVATE core-lib) 

# Latency benchmark (not part of ctest: timing-dependent). Run from the repo root:
#   ./build/src/latency-bench [seconds]
add_executable(latency-bench ${CMAKE_SOURCE_DIR}/tools/latency_bench.cpp)
target_compile_definitions(latency-bench PUBLIC SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE)
target_link_libraries(latency-bench PRIVATE core-lib)
