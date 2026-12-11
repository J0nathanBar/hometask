# tests/CMakeLists.txt

enable_testing()

find_package(GTest QUIET)

if (NOT GTest_FOUND)
    message(STATUS "GTest not found; fetching via FetchContent...")
    include(FetchContent)
    set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
    )
    FetchContent_MakeAvailable(googletest)
endif()

# After potential FetchContent, try to locate targets
if (TARGET GTest::gtest OR TARGET gtest)
    file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS 
        ${CMAKE_SOURCE_DIR}/tests/*.cpp
        ${CMAKE_SOURCE_DIR}/tests/components/*.cpp 
        ${CMAKE_SOURCE_DIR}/tests/mocks/*.cpp)
    if (TEST_SOURCES)
        add_executable(unit-tests ${TEST_SOURCES})
        target_include_directories(unit-tests PRIVATE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/tests)
        
        # Link against source libraries
        target_link_libraries(unit-tests PRIVATE core-lib)
        
        if (TARGET GTest::gtest)
            target_link_libraries(unit-tests PRIVATE GTest::gtest GTest::gmock)
        else()
            target_link_libraries(unit-tests PRIVATE gtest gmock)
        endif()
        add_test(NAME unit-tests COMMAND unit-tests)
    else()
        message(STATUS "No test sources found under tests/components or tests/mocks.")
    endif()
else()
    message(STATUS "GTest not available; tests target will be skipped.")
endif() 