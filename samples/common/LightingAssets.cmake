# Run explicitly with cmake -P. A regular configure never contacts the network.
cmake_minimum_required(VERSION 3.25)
set(directory "${CMAKE_CURRENT_LIST_DIR}/../../thirdparty/pbr-lighting")
set(pex "https://raw.githubusercontent.com/pex-gl/pex-renderer/d793e826b47b177c600b8af1e4834ee53086e05a/examples/assets/envmaps")
set(helmet "https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/6927e3f720516e33929f0361d564a2c075f4b3d2/Models/DamagedHelmet/glTF")

function(fetch name url hash)
    set(path "${directory}/${name}")
    if(EXISTS "${path}")
        file(SHA256 "${path}" actual)
        if(NOT actual STREQUAL hash)
            message(FATAL_ERROR "Unexpected contents at ${path}. Move it aside before retrying.")
        endif()
        return()
    endif()
    message(STATUS "Fetching ${name}")
    file(DOWNLOAD "${url}" "${path}.part" EXPECTED_HASH "SHA256=${hash}" TLS_VERIFY ON TIMEOUT 120)
    file(RENAME "${path}.part" "${path}")
endfunction()

file(MAKE_DIRECTORY "${directory}/helmet")
# Poly Haven, CC0. Garage by Bernhard Vogl, non-commercial use with credit.
fetch(artist_workshop_2k.hdr "${pex}/Artist%20Workshop/artist_workshop_2k.hdr"
    09e871a2f2bb34395a6c21c9bea78b0e5d9cd3abff4d6da47c547da373342159)
fetch(garage.hdr "${pex}/garage/garage.hdr"
    65beb343737df3cced92ef605dd3fb0e3021e1083eeab91aa77202395814c773)

# Khronos credits and reuse terms are linked from samples/hello/README.md.
function(fetch_helmet name hash)
    fetch("helmet/${name}" "${helmet}/${name}" "${hash}")
endfunction()
fetch_helmet(DamagedHelmet.gltf efe99dfac198094a30c71dc02a4d3421f0eef6bf335aeb695daa4d62134cd93f)
fetch_helmet(DamagedHelmet.bin 61b33ead6aa3de23f39f02aaf0965bc3988575716a768f45b15d5ea3fb783fdf)
fetch_helmet(Default_AO.jpg 7024051b65ed2ead8d24ebc9bd5ea61d4c21639a57b15dab29870668bcc6b90f)
fetch_helmet(Default_albedo.jpg 2dc95e87aeb0cd7c8a65ef0eb8b23212388da0534ca379811427a9a8780511f5)
fetch_helmet(Default_emissive.jpg dd0057989f22f93a4ab796d06ebf85a7c12fbfae1d59a86ae8b0c54770dc1159)
fetch_helmet(Default_metalRoughness.jpg 0f05e7ffbeaa974f7d2c83436b04109969966d64ab188cbc3a19a265a0a69ae0)
fetch_helmet(Default_normal.jpg f253ba09a90a86ffd8a807dc45d7953111f8b3421e15d7a21d1e915b01dd33c1)
message(STATUS "Lighting references verified. Reconfigure the samples to stage them.")
