cmake_minimum_required(VERSION 3.20)

project(FluidSim3D
    VERSION 0.1.0
    DESCRIPTION "P10 - 3D simulacija nekompresibilnog fluida (Stable Fluids, MAC mreza)"
    LANGUAGES C CXX)

if(MSVC)
    add_compile_options(/Z7)
    add_link_options(/DEBUG /OPT:REF /OPT:NOICF)
endif()

option(FLUID_BUILD_TESTS "Prevedi GoogleTest testove (T1-T6)" ON)
option(FLUID_WITH_ZLIB "zlib kompresija za binarni .vti izvoz (preuzima zlib 1.3.1, ~1 MB izvornog koda)" ON)
option(FLUID_WITH_OPENMP "OpenMP implementacija (--impl omp); bez nje program ima samo serijsku" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Single-config generatori (Ninja, Makefile): podrazumijevano Release
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Biblioteka, da program i testovi koriste isti prevedeni kod.
add_library(fluid_core STATIC
    src/Grid3D.cpp
    src/SimConfig.cpp
    src/FluidSolver.cpp
    src/Source.cpp
    src/Advection.cpp
    src/Forces.cpp
    src/Pressure.cpp
    src/Parallel.cpp
    src/VTKExporter.cpp
    src/RunInfo.cpp
    src/BenchCsv.cpp
    src/FieldDump.cpp
    src/Mesh.cpp
    src/MeshVoxelizer.cpp
)
target_include_directories(fluid_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(fluid_core PRIVATE _CRT_SECURE_NO_WARNINGS)

# Podaci o buildu za CSV mjerenja: commit (osvjezava se pri svakom buildu) i flagovi kompajlera.
set(FLUID_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_target(fluid_git_info
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
            -DOUT=${FLUID_GENERATED_DIR}/fluid_build_info.h
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/git_info.cmake
    BYPRODUCTS ${FLUID_GENERATED_DIR}/fluid_build_info.h
    VERBATIM)
add_dependencies(fluid_core fluid_git_info)
target_include_directories(fluid_core PRIVATE ${FLUID_GENERATED_DIR})
set(FLUID_CONFIG_FLAGS
    "$<$<CONFIG:Release>:${CMAKE_CXX_FLAGS_RELEASE}>$<$<CONFIG:Debug>:${CMAKE_CXX_FLAGS_DEBUG}>$<$<CONFIG:RelWithDebInfo>:${CMAKE_CXX_FLAGS_RELWITHDEBINFO}>$<$<CONFIG:MinSizeRel>:${CMAKE_CXX_FLAGS_MINSIZEREL}>")
target_compile_definitions(fluid_core PRIVATE
    "FLUID_BUILD_TYPE=\"$<CONFIG>\""
    "FLUID_CXX_FLAGS=\"${CMAKE_CXX_FLAGS} ${FLUID_CONFIG_FLAGS}\"")
if(WIN32)
    target_link_libraries(fluid_core PUBLIC user32)
endif()

# zlib (samo za kompresovani .vti; isti algoritam koji koristi VTK-ov vtkZLibDataCompressor).
# Prevodi se direktno iz izvornih fajlova: zlib-ov CMakeLists trazi CMake < 3.5, sto CMake 4 odbija.
if(FLUID_WITH_ZLIB)
    include(FetchContent)
    FetchContent_Declare(
        zlib_src
        URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
        URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR _bez_cmake_   # samo preuzmi; bez add_subdirectory (vidi gore)
    )
    FetchContent_MakeAvailable(zlib_src)
    add_library(fluid_zlib STATIC
        ${zlib_src_SOURCE_DIR}/adler32.c  ${zlib_src_SOURCE_DIR}/compress.c
        ${zlib_src_SOURCE_DIR}/crc32.c    ${zlib_src_SOURCE_DIR}/deflate.c
        ${zlib_src_SOURCE_DIR}/inflate.c  ${zlib_src_SOURCE_DIR}/inffast.c
        ${zlib_src_SOURCE_DIR}/inftrees.c ${zlib_src_SOURCE_DIR}/trees.c
        ${zlib_src_SOURCE_DIR}/uncompr.c  ${zlib_src_SOURCE_DIR}/zutil.c)
    target_include_directories(fluid_zlib PUBLIC ${zlib_src_SOURCE_DIR})
    if(MSVC)
        target_compile_options(fluid_zlib PRIVATE /W0)
        target_compile_definitions(fluid_zlib PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE)
    endif()
    target_link_libraries(fluid_core PUBLIC fluid_zlib)
    target_compile_definitions(fluid_core PUBLIC FLUID_HAVE_ZLIB=1)
else()
    target_compile_definitions(fluid_core PUBLIC FLUID_HAVE_ZLIB=0)
endif()

if(MSVC)
    # /utf-8: komentari sadrze nasa slova; /permissive-: strogi standard
    target_compile_options(fluid_core PUBLIC /W4 /permissive- /utf-8)
else()
    target_compile_options(fluid_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

# OpenMP (--impl omp). Isti kod sluzi i serijskoj verziji: petlje imaju klauzulu if(omp_), pa se uz
# --impl serial izvrsavaju u jednoj niti (vidi include/Parallel.h).
# MSVC: /openmp:llvm umjesto /openmp, jer /openmp podrzava samo OpenMP 2.0 (bez collapse, reduction(max:),
# OMP_PROC_BIND/OMP_PLACES koje postavlja bench/run_benchmarks.py). Treba libomp140.x86_64.dll; kopira se
# pored exe-a ispod, jer ga Windows nema uvijek u System32.
set(FLUID_OPENMP_DLL "")
if(FLUID_WITH_OPENMP)
    if(MSVC)
        target_compile_options(fluid_core PUBLIC /openmp:llvm)
        # cl.exe je u VC/Tools/MSVC/<ver>/bin/Hostx64/x64; DLL je u VC/Redist/MSVC/<ver>/debug_nonredist/x64/...
        get_filename_component(_vc_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        foreach(_i RANGE 5)
            get_filename_component(_vc_dir "${_vc_dir}" DIRECTORY)
        endforeach()
        file(GLOB FLUID_OPENMP_DLL
            "${_vc_dir}/Redist/MSVC/*/debug_nonredist/x64/Microsoft.VC*.OpenMP.LLVM/libomp140.x86_64.dll")
        list(SORT FLUID_OPENMP_DLL)
        list(REVERSE FLUID_OPENMP_DLL)
        list(LENGTH FLUID_OPENMP_DLL _n)
        if(_n GREATER 0)
            list(GET FLUID_OPENMP_DLL 0 FLUID_OPENMP_DLL)
        else()
            set(FLUID_OPENMP_DLL "")
            message(WARNING "libomp140.x86_64.dll nije nadjen u ${_vc_dir}/Redist; program ga trazi u PATH-u")
        endif()
    else()
        find_package(OpenMP REQUIRED COMPONENTS CXX)
        target_link_libraries(fluid_core PUBLIC OpenMP::OpenMP_CXX)
    endif()
    target_compile_definitions(fluid_core PUBLIC FLUID_HAVE_OPENMP=1)
else()
    target_compile_definitions(fluid_core PUBLIC FLUID_HAVE_OPENMP=0)
    # #pragma omp bez OpenMP-a je samo nepoznata direktiva
    if(MSVC)
        target_compile_options(fluid_core PUBLIC /wd4068)
    else()
        target_compile_options(fluid_core PUBLIC -Wno-unknown-pragmas)
    endif()
endif()

function(fluid_copy_openmp_dll target)
    if(FLUID_OPENMP_DLL)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FLUID_OPENMP_DLL}" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endif()
endfunction()

add_executable(fluid_serial src/main.cpp)
target_link_libraries(fluid_serial PRIVATE fluid_core)
fluid_copy_openmp_dll(fluid_serial)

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
    add_executable(test_solver tests/test_solver.cpp tests/test_bench.cpp tests/test_viz.cpp tests/test_omp.cpp)
    target_link_libraries(test_solver PRIVATE fluid_core GTest::gtest_main)
    fluid_copy_openmp_dll(test_solver)
    # testovi koji citaju modele (models/...) ne zavise od radnog foldera ctest-a
    target_compile_definitions(test_solver PRIVATE "FLUID_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")

    include(GoogleTest)
    # Otkrivanje pri pokretanju ctest-a, ne odmah poslije linkovanja: na Windowsu antivirus zna
    # nakratko zakljucati tek napravljen exe, pa bi build povremeno pao bez stvarne greske.
    gtest_discover_tests(test_solver DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
endif()
