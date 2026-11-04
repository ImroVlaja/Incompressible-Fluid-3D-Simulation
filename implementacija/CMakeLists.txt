cmake_minimum_required(VERSION 3.20)

project(FluidSim3D
    VERSION 0.1.0
    DESCRIPTION "P10 - 3D simulacija nekompresibilnog fluida (Stable Fluids, MAC mreza)"
    LANGUAGES CXX)



# Opcije
# ---------------------------------------------------------------------------
option(FLUID_BUILD_TESTS "Prevedi GoogleTest testove (T1-T6)" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Single-config generatori (Ninja, Makefile): podrazumijevano Release
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()




# Jezgro simulacije (biblioteka koju koriste i program i testovi)
# ---------------------------------------------------------------------------
add_library(fluid_core STATIC
    src/Grid3D.cpp
    src/SimConfig.cpp
    src/FluidSolver.cpp
    src/VTKExporter.cpp
)
target_include_directories(fluid_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(MSVC)
    # /utf-8: komentari sadrze nasa slova; /permissive-: strogi standard
    target_compile_options(fluid_core PUBLIC /W4 /permissive- /utf-8)
else()
    target_compile_options(fluid_core PUBLIC -Wall -Wextra -Wpedantic)
endif()



# Glavni program (serijska implementacija)
# ---------------------------------------------------------------------------
add_executable(fluid_serial src/main.cpp)
target_link_libraries(fluid_serial PRIVATE fluid_core)



# Testovi (GoogleTest + CTest)
# ---------------------------------------------------------------------------
if(FLUID_BUILD_TESTS)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    enable_testing()
    add_executable(test_solver tests/test_solver.cpp)
    target_link_libraries(test_solver PRIVATE fluid_core GTest::gtest_main)

    include(GoogleTest)
    gtest_discover_tests(test_solver)
endif()
