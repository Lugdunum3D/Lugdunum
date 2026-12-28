# The build may run in a different console from the configure step.
# Match the bytes Ninja will see, without a second code page conversion.
file(READ "${rules}" contents)
string(REGEX MATCH "(^|\n)msvc_deps_prefix = ([^\r\n]+)" match "${contents}")
set(prefix "${CMAKE_MATCH_2}")
execute_process(COMMAND "${compiler}" /nologo /Zs /showIncludes probe.cpp
                ENCODING NONE OUTPUT_VARIABLE output ERROR_VARIABLE output
                COMMAND_ERROR_IS_FATAL ANY)
string(FIND "\n${output}" "\n${prefix}" found)
if(NOT prefix OR found EQUAL -1)
    message(FATAL_ERROR
        "MSVC /showIncludes output does not match the Ninja build rules. "
        "Use the same console encoding for configure and build.\n"
        "Run chcp 65001 in an x64 Developer Command Prompt, rerun CMake with "
        "--fresh, then rebuild with --clean-first.")
endif()
