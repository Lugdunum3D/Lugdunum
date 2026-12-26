if(GIT_EXECUTABLE)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" describe --always --dirty "--exclude=*"
        WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
        OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
    )
endif()
if(NOT revision)
    set(revision "unknown")
endif()
file(CONFIGURE OUTPUT SampleRevision.hpp CONTENT "#define SAMPLE_REVISION \"@revision@\"\n" @ONLY)
