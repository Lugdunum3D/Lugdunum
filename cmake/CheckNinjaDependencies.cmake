# Ninja parses localized /showIncludes lines. An encoding mismatch can leave
# a successful build with no header dependencies, even on a French MSVC host.
function(lug_check_ninja_dependencies)
    if(NOT (CMAKE_HOST_WIN32 AND CMAKE_GENERATOR MATCHES "^Ninja" AND
            CMAKE_C_COMPILER_ID STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC"))
        return()
    endif()

    # Build objects only. Unique names let us check both languages without
    # depending on Ninja's object paths or on the number of system headers.
    set(probe "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/LugNinjaCheck")
    file(MAKE_DIRECTORY "${probe}")
    file(WRITE "${probe}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.25)
project(LugNinjaCheck C CXX)
add_library(check_includes OBJECT probe.c probe.cpp)
]=])
    foreach(ext IN ITEMS c cpp)
        file(WRITE "${probe}/nested_${ext}.h" "#define LUG_PROBE 1\n")
        file(WRITE "${probe}/direct_${ext}.h" "#include \"nested_${ext}.h\"\n")
        file(WRITE "${probe}/probe.${ext}" "#include \"direct_${ext}.h\"\nint probe_${ext} = LUG_PROBE;\n")
    endforeach()

    try_compile(built PROJECT LugNinjaCheck SOURCE_DIR "${probe}" BINARY_DIR "${probe}/build"
                TARGET check_includes NO_CACHE OUTPUT_VARIABLE log)
    if(NOT built)
        message(FATAL_ERROR "Could not compile the Ninja header check:\n${log}")
    endif()
    execute_process(COMMAND "${CMAKE_MAKE_PROGRAM}" -C "${probe}/build" -t deps
                    OUTPUT_VARIABLE deps COMMAND_ERROR_IS_FATAL ANY)
    foreach(header IN ITEMS direct_c.h nested_c.h direct_cpp.h nested_cpp.h)
        string(FIND "${deps}" "/${header}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR
                "Ninja did not record ${header} with MSVC ${MSVC_VERSION}. "
                "Editing headers could leave stale objects.\n"
                "Run chcp 65001 in an x64 Developer Command Prompt, then rerun "
                "CMake with --fresh and rebuild with --clean-first in the same terminal.")
        endif()
    endforeach()

    # One order-only prerequisite per build, including individual sample targets.
    add_custom_target(lug-check-ninja
        COMMAND "${CMAKE_COMMAND}" "-Dcompiler=${CMAKE_CXX_COMPILER}"
                "-Drules=${CMAKE_BINARY_DIR}/CMakeFiles/rules.ninja"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CheckNinjaPrefix.cmake"
        WORKING_DIRECTORY "${probe}"
        COMMENT "Checking MSVC header tracking for Ninja"
        VERBATIM)
endfunction()
