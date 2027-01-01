cmake_minimum_required(VERSION 3.25)

# Export only the API, SDK sources and AMD's two shader tools. Keep generated
# files and the patch inside the build tree, even for an existing checkout.
set(paths LICENSE.txt ffx-api sdk/include sdk/src sdk/CMakeLists.txt sdk/toolchain.cmake
    sdk/tools/binary_store/FidelityFX_SC.exe sdk/tools/binary_store/glslangValidator.exe)
function(run)
    execute_process(COMMAND ${ARGV} WORKING_DIRECTORY "${SOURCE}" COMMAND_ERROR_IS_FATAL ANY)
endfunction()

run("${GIT}" init --quiet)
run("${GIT}" config --local core.autocrlf false)
if(LOCAL_SDK)
    # Read only the selected objects, even in a partial clone. Never touch the
    # user's index or copy uncommitted work into the SDK build.
    execute_process(COMMAND "${GIT}" -C "${LOCAL_SDK}" rev-parse --path-format=absolute --git-path objects
        OUTPUT_VARIABLE objects OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    set(ENV{GIT_ALTERNATE_OBJECT_DIRECTORIES} "${objects}")
    set(ENV{GIT_NO_LAZY_FETCH} 1)
else()
    run("${GIT}" config remote.origin.url https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK.git)
    run("${GIT}" fetch --no-tags --depth=1 --filter=blob:none origin "${REVISION}")
    # A sparse checkout fetches the required blobs in a single batch.
    list(TRANSFORM paths PREPEND "/" OUTPUT_VARIABLE sparse_paths)
    run("${GIT}" sparse-checkout set --no-cone ${sparse_paths})
    run("${GIT}" checkout --quiet --detach "${REVISION}")
endif()
# Always restore the original inputs when retrying an interrupted build.
run("${GIT}" checkout "${REVISION}" -- ${paths})
run("${GIT}" apply --check "${PATCH}")
run("${GIT}" apply "${PATCH}")
