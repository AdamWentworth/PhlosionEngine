cmake_minimum_required(VERSION 3.22)

string(RANDOM LENGTH 12 suffix)
set(root "${TEST_ROOT}/package-${suffix}")
set(package "${root}/relocated game")
set(cwd "${root}/isolated cwd")
file(MAKE_DIRECTORY "${cwd}")

execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_ROOT}"
    --config "${CONFIGURATION}" --prefix "${package}" --component FixtureRuntime
    TIMEOUT 40 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
file(WRITE "${root}/install.log" "${output}\n${errors}")
if (NOT result STREQUAL "0")
    message(FATAL_ERROR "Installing the standalone fixture failed (${result}). See ${root}/install.log")
endif()
file(GLOB executables RELATIVE "${package}" "${package}/*.exe")
file(GLOB editor_files "${package}/Qt*.dll" "${package}/*Editor*.dll" "${package}/platforms")
if (NOT executables STREQUAL "PublicAssetFixtureRuntime.exe" OR editor_files OR
    NOT EXISTS "${package}/shaders/vulkan/debug.vert.spv" OR
    NOT EXISTS "${package}/dxcompiler.dll" OR NOT EXISTS "${package}/dxil.dll")
    message(FATAL_ERROR "The standalone fixture has incorrect runtime files. See ${root}/install.log")
endif()

set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
unset(ENV{PHLOSION_VULKAN_SHADER_DIR})
execute_process(COMMAND "${package}/PublicAssetFixtureRuntime.exe" --help
    WORKING_DIRECTORY "${cwd}" TIMEOUT 10 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT output MATCHES "--cooked-root")
    message(FATAL_ERROR "The relocated fixture could not load (${result}).\n${output}\n${errors}")
endif()

foreach(pass IN ITEMS first second)
    set(source "${root}/source ${pass}")
    set(project "${source}/phlosion.project.json")
    set(content "${root}/content ${pass}")
    file(MAKE_DIRECTORY "${source}")
    file(COPY_FILE "${PROJECT}" "${project}")
    execute_process(COMMAND "${COOKER}" "${project}" "${content}" --scene=fixture/alternate
        WORKING_DIRECTORY "${cwd}" TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "0")
        message(FATAL_ERROR "The ${pass} fixture cook failed (${result}).\n${output}\n${errors}")
    endif()
    file(GLOB_RECURSE paths LIST_DIRECTORIES FALSE RELATIVE "${content}" "${content}/*")
    list(SORT paths)
    set(inventory "")
    foreach(path IN LISTS paths)
        file(SHA256 "${content}/${path}" digest)
        string(APPEND inventory "${digest}  ${path}\n")
    endforeach()
    file(WRITE "${root}/${pass}-content.sha256" "${inventory}")
    if (pass STREQUAL "first")
        set(expected "${inventory}")
        file(RENAME "${content}" "${package}/content")
    elseif (NOT inventory STREQUAL expected)
        message(FATAL_ERROR "The same scene cooked to different bytes. See ${root}/*-content.sha256")
    endif()
endforeach()
if (NOT EXISTS "${package}/content/fixture/scene-b.phscene")
    message(FATAL_ERROR "The cook did not produce the alternate fixture scene.")
endif()

if (CHECK_RENDERS)
    foreach(api IN ITEMS d3d12 vulkan)
        set(handshake "${root}/${api}.json")
        set(screenshot "${root}/${api}.png")
        set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${screenshot}")
        set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "2")
        set(ENV{PHLOSION_BACKEND_SCREENSHOT_DEFER} "0")
        execute_process(COMMAND "${package}/PublicAssetFixtureRuntime.exe" "--api=${api}"
            "--cooked-root=${package}/content" --scene=fixture/alternate "--handshake=${handshake}"
            --width=640 --height=360 --screenshot-frame=2
            WORKING_DIRECTORY "${cwd}" TIMEOUT 25
            RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
        file(WRITE "${root}/${api}.log" "${output}\n${errors}")
        if (NOT result STREQUAL "0" OR NOT EXISTS "${handshake}" OR NOT EXISTS "${screenshot}" OR
            NOT output MATCHES "size=640x360 frame=2")
            message(FATAL_ERROR "The installed fixture failed on ${api} (${result}). See ${root}/${api}.log")
        endif()
        file(READ "${handshake}" data)
        string(JSON backend GET "${data}" actual_backend)
        string(JSON scene GET "${data}" active root)
        string(JSON hash GET "${data}" active content_hash)
        if (NOT backend STREQUAL api OR NOT scene STREQUAL "fixture/scene-b" OR
            (DEFINED captured_hash AND NOT hash STREQUAL captured_hash))
            message(FATAL_ERROR "The runtime loaded unexpected cooked data. See ${handshake}")
        endif()
        set(captured_hash "${hash}")
    endforeach()
endif()
