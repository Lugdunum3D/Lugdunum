lug_add_desktop_sample(hello config/input.ini ${LUG_HELMET_RESOURCES})
target_link_libraries(hello PRIVATE lug-sample-benchmark)
target_sources(hello PRIVATE include/Reference.hpp ../common/LightingPreset.cpp)

# Keep the original sample buildable even if a download was interrupted.
set(assets "${PROJECT_SOURCE_DIR}/thirdparty/pbr-lighting")
set(files artist_workshop_2k.hdr helmet/DamagedHelmet.gltf helmet/DamagedHelmet.bin
    helmet/Default_albedo.jpg helmet/Default_AO.jpg helmet/Default_emissive.jpg
    helmet/Default_metalRoughness.jpg helmet/Default_normal.jpg)
foreach(asset IN LISTS files)
    if(NOT EXISTS "${assets}/${asset}")
        message(STATUS "Hello: optional lighting assets unavailable (see samples/hello/README.md)")
        return()
    endif()
endforeach()

set(lighting "${CMAKE_CURRENT_BINARY_DIR}/lighting")
foreach(asset IN LISTS files)
    configure_file("${assets}/${asset}" "${lighting}/${asset}" COPYONLY)
endforeach()
add_executable(lug-workshop-backdrop ../common/WorkshopBackdrop.cpp)
add_custom_command(OUTPUT "${lighting}/workshop-soft.ppm"
    COMMAND lug-workshop-backdrop "${assets}/artist_workshop_2k.hdr" "${lighting}/workshop-soft.ppm"
    DEPENDS lug-workshop-backdrop "${assets}/artist_workshop_2k.hdr" VERBATIM)
target_sources(hello PRIVATE "${lighting}/workshop-soft.ppm")
set(LUG_HELLO_REFERENCES ON PARENT_SCOPE)
