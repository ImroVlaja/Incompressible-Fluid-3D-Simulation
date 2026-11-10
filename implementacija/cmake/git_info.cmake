# Pokrece se pri svakom buildu (ne samo pri konfigurisanju), da CSV mjerenja uvijek navodi
# commit iz kojeg je program preveden. Fajl se prepisuje samo kad se sadrzaj promijeni,
# da se biblioteka ne prevodi ponovo bez potrebe.
#   cmake -DSRC=<repo> -DOUT=<fluid_build_info.h> -P git_info.cmake
set(commit "nepoznato")
set(dirty 0)
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short=12 HEAD
        WORKING_DIRECTORY "${SRC}" OUTPUT_VARIABLE out RESULT_VARIABLE rc
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(rc EQUAL 0)
        set(commit "${out}")
        execute_process(COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no
            WORKING_DIRECTORY "${SRC}" OUTPUT_VARIABLE changes ERROR_QUIET)
        if(NOT changes STREQUAL "")
            set(dirty 1)
        endif()
    endif()
endif()

set(content "#pragma once\n#define FLUID_GIT_COMMIT \"${commit}\"\n#define FLUID_GIT_DIRTY ${dirty}\n")
file(WRITE "${OUT}.tmp" "${content}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${OUT}.tmp" "${OUT}")
file(REMOVE "${OUT}.tmp")
