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

if(MSVC)
    # AVX2 u Release buildu; u CMAKE_CXX_FLAGS_RELEASE da ga zabiljezi i CSV (kolona flagovi). Uz /arch:AVX2 je
    # __AVX2__ definisan, pa se prevode i rucna AVX2 jezgra (crveno-crni pritisak, Pressure.cpp).
    string(APPEND CMAKE_CXX_FLAGS_RELEASE " /arch:AVX2")
else()
    # gcc/clang: -mavx2 (bez -mfma, da racun ostane bez FMA kao u skalarnoj putanji, bit-po-bit isti)
    option(FLUID_AVX2 "gcc/clang: prevedi sa -mavx2 (AVX2 jezgra i auto-vektorizacija)" OFF)
    if(FLUID_AVX2)
        string(APPEND CMAKE_CXX_FLAGS_RELEASE " -mavx2")
    endif()
endif()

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
    src/ModelAnimation.cpp
    src/Probe.cpp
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
    #target_compile_options(fluid_core PRIVATE $<$<CONFIG:Release>:/arch:AVX2 /Qvec-report:2>)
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

# fluid_app: simulacija + prikaz u jednom programu (VTK, isti motor kao ParaView). fluid_serial,
# benchmark i izvoz za ParaView se ne mijenjaju; bez FLUID_WITH_RENDER VTK nije potreban.
# VTK se trazi ovim redom: -DVTK_DIR=..., zatim extern/vtk-<ver>-msvc-x64 (tools/build_vtk.ps1),
# zatim zip sa FLUID_VTK_URL (preveden VTK koji je jedan clan tima podijelio).
option(FLUID_WITH_RENDER "fluid_app: simulacija + prikaz (treba VTK, vidi tools/build_vtk.ps1)" OFF)
set(FLUID_VTK_VERSION "9.6.2" CACHE STRING "Verzija VTK-a za fluid_app")
set(FLUID_VTK_URL "" CACHE STRING "URL zip-a sa prevedenim VTK-om (tools/build_vtk.ps1 -Zip)")
set(FLUID_VTK_SHA256 "" CACHE STRING "SHA256 tog zip-a")
if(FLUID_WITH_RENDER)
    string(REGEX MATCH "^[0-9]+\\.[0-9]+" _vtk_mm "${FLUID_VTK_VERSION}")
    set(_vtk_local "${CMAKE_CURRENT_SOURCE_DIR}/extern/vtk-${FLUID_VTK_VERSION}-msvc-x64")
    if(NOT VTK_DIR OR NOT EXISTS "${VTK_DIR}")
        if(EXISTS "${_vtk_local}/lib/cmake/vtk-${_vtk_mm}/vtk-config.cmake")
            set(VTK_DIR "${_vtk_local}/lib/cmake/vtk-${_vtk_mm}" CACHE PATH "" FORCE)
        elseif(EXISTS "${_vtk_local}/vtk-${FLUID_VTK_VERSION}-msvc-x64/lib/cmake/vtk-${_vtk_mm}/vtk-config.cmake")
            # zip raspakovan Explorerom ("Extract All" doda jos jedan folder istog imena)
            set(VTK_DIR "${_vtk_local}/vtk-${FLUID_VTK_VERSION}-msvc-x64/lib/cmake/vtk-${_vtk_mm}" CACHE PATH "" FORCE)
        elseif(FLUID_VTK_URL)
            include(FetchContent)
            if(FLUID_VTK_SHA256)
                FetchContent_Declare(fluid_vtk URL "${FLUID_VTK_URL}" URL_HASH SHA256=${FLUID_VTK_SHA256}
                    DOWNLOAD_EXTRACT_TIMESTAMP TRUE SOURCE_SUBDIR _bez_cmake_)
            else()
                FetchContent_Declare(fluid_vtk URL "${FLUID_VTK_URL}"
                    DOWNLOAD_EXTRACT_TIMESTAMP TRUE SOURCE_SUBDIR _bez_cmake_)
            endif()
            FetchContent_MakeAvailable(fluid_vtk)
            set(VTK_DIR "${fluid_vtk_SOURCE_DIR}/lib/cmake/vtk-${_vtk_mm}" CACHE PATH "" FORCE)
        endif()
    endif()
    find_package(VTK ${_vtk_mm} QUIET COMPONENTS
        RenderingOpenGL2 RenderingVolumeOpenGL2 RenderingUI InteractionStyle InteractionWidgets
        RenderingFreeType IOXML IOGeometry IOImage FiltersCore FiltersGeneral FiltersSources)
    if(NOT VTK_FOUND)
        message(FATAL_ERROR
            "FLUID_WITH_RENDER=ON, ali VTK ${FLUID_VTK_VERSION} nije nadjen.\n"
            "  - prevedi ga jednom: powershell -ExecutionPolicy Bypass -File ../tools/build_vtk.ps1\n"
            "  - ili zadaj -DFLUID_VTK_URL=<zip od clana tima> (i -DFLUID_VTK_SHA256=...)\n"
            "  - ili -DVTK_DIR=<prefix>/lib/cmake/vtk-${_vtk_mm}\n"
            "${VTK_NOT_FOUND_MESSAGE}")
    endif()
    message(STATUS "fluid_app: VTK ${VTK_VERSION} iz ${VTK_DIR}")

    add_executable(fluid_app
        src/app/app_main.cpp
        src/render/AnimatedMesh.cpp
        src/render/FrameStore.cpp
        src/render/MovieWriter.cpp
        src/render/PvdLoader.cpp
        src/render/RoomScene.cpp
        src/render/SceneStyle.cpp
        src/render/Viewer.cpp)
    target_link_libraries(fluid_app PRIVATE fluid_core ${VTK_LIBRARIES})
    vtk_module_autoinit(TARGETS fluid_app MODULES ${VTK_LIBRARIES})
    target_compile_definitions(fluid_app PRIVATE "FLUID_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")
    fluid_copy_openmp_dll(fluid_app)
    # VTK DLL-ovi pored exe-a, da program radi bez podesavanja PATH-a
    add_custom_command(TARGET fluid_app POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:fluid_app> $<TARGET_FILE_DIR:fluid_app>
        COMMAND_EXPAND_LISTS
        VERBATIM)
endif()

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
    # AnimatedMesh (citac prikaz.bin) i MovieWriter (GIF/AVI) nemaju VTK zavisnosti, pa se testiraju i bez FLUID_WITH_RENDER.
    add_executable(test_solver tests/test_solver.cpp tests/test_bench.cpp tests/test_viz.cpp tests/test_omp.cpp
        src/render/AnimatedMesh.cpp src/render/MovieWriter.cpp src/render/RoomScene.cpp)
    target_link_libraries(test_solver PRIVATE fluid_core GTest::gtest_main)
    fluid_copy_openmp_dll(test_solver)
    # testovi koji citaju modele (models/...) ne zavise od radnog foldera ctest-a
    target_compile_definitions(test_solver PRIVATE "FLUID_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")

    include(GoogleTest)
    # Otkrivanje pri pokretanju ctest-a, ne odmah poslije linkovanja: na Windowsu antivirus zna
    # nakratko zakljucati tek napravljen exe, pa bi build povremeno pao bez stvarne greske.
    gtest_discover_tests(test_solver DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60)
endif()
