cmake_minimum_required(VERSION 3.22)

string(RANDOM LENGTH 12 suffix)
set(prefix "${TEST_ROOT}/relocated editor-${suffix}")
set(cwd "${TEST_ROOT}/isolated-cwd")
file(MAKE_DIRECTORY "${TEST_ROOT}" "${cwd}")
foreach(component IN ITEMS QtEditor QtEditorSample)
    execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_ROOT}"
        --config "${CONFIGURATION}" --prefix "${prefix}" --component "${component}"
        TIMEOUT 40 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "0")
        message(FATAL_ERROR "Installing ${component} failed (${result}).\n${output}\n${errors}")
    endif()
endforeach()
if (NOT EXISTS "${prefix}/platforms/qwindows.dll" AND NOT EXISTS "${prefix}/platforms/qwindowsd.dll")
    message(FATAL_ERROR "The staged editor is missing the Windows Qt platform plugin.")
endif()
if (NOT EXISTS "${prefix}/shaders/vulkan/debug.vert.spv" OR
    NOT EXISTS "${prefix}/PublicAssetFixtureEditorPlugin.dll" OR
    NOT EXISTS "${prefix}/PublicAssetFixture.phlosion.project.json" OR
    NOT EXISTS "${prefix}/PublicAssetFixtureCook.exe" OR
    NOT EXISTS "${prefix}/PublicAssetFixtureRuntime.exe")
    message(FATAL_ERROR "The staged editor is missing its shaders or sample files.")
endif()

set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
unset(ENV{QT_PLUGIN_PATH})
unset(ENV{QT_QPA_PLATFORM_PLUGIN_PATH})
set(ENV{QT_QPA_PLATFORM} "windows")
execute_process(
    COMMAND "${prefix}/PhlosionQtEditor.exe" --help
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT output MATCHES "--viewport-size")
    message(FATAL_ERROR "The relocated Qt editor could not start (${result}).\n${output}\n${errors}")
endif()

execute_process(
    COMMAND "${prefix}/PhlosionSceneEdit.exe" "--project=${prefix}/PublicAssetFixture.phlosion.project.json"
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT output MATCHES "phlosion-scene-edit-report-v1" OR NOT output MATCHES "\"id\":\"marker\"")
    message(FATAL_ERROR "The relocated scene editor could not inspect the sample (${result}).\n${output}\n${errors}")
endif()

set(cooked "${TEST_ROOT}/cooked sample-${suffix}")
execute_process(
    COMMAND "${prefix}/PublicAssetFixtureCook.exe" "${prefix}/PublicAssetFixture.phlosion.project.json" "${cooked}"
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT EXISTS "${cooked}/fixture/scene-a.phscene")
    message(FATAL_ERROR "The relocated sample could not cook its scene (${result}).\n${output}\n${errors}")
endif()
if (NOT CHECK_RENDERS)
    return()
endif()

set(ENV{PHLOSION_VULKAN_SHADER_DIR} "")
foreach(api IN ITEMS d3d12 vulkan)
    set(metrics "${prefix}/${api}-metrics.json")
    set(screenshot "${prefix}/${api}.png")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${screenshot}")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "2")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_DEFER} "0")
    execute_process(
        COMMAND "${prefix}/PhlosionQtEditor.exe" "--renderer=${api}" --hidden --viewport-size=640x360
            --frames=5 "--state-directory=${prefix}/profile" "--metrics-output=${metrics}"
        WORKING_DIRECTORY "${cwd}"
        TIMEOUT 45 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${prefix}/${api}.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT EXISTS "${metrics}" OR NOT EXISTS "${screenshot}")
        message(FATAL_ERROR "The relocated editor failed on ${api} (${result}). See ${prefix}/${api}.log")
    endif()
    file(READ "${metrics}" data)
    string(JSON backend GET "${data}" renderer backend)
    string(JSON project GET "${data}" project id)
    if (NOT backend STREQUAL api OR NOT project STREQUAL "phlosion-public-asset-fixture" OR
        NOT output MATCHES "size=640x360 frame=2")
        message(FATAL_ERROR "The relocated editor did not render its sample on ${api}. See ${prefix}/${api}.log")
    endif()

    set(screenshot "${prefix}/runtime-${api}.png")
    set(handshake "${prefix}/runtime-${api}.json")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${screenshot}")
    execute_process(
        COMMAND "${prefix}/PublicAssetFixtureRuntime.exe" "--api=${api}" "--cooked-root=${cooked}"
            "--handshake=${handshake}" --width=640 --height=360 --screenshot-frame=2
        WORKING_DIRECTORY "${cwd}"
        TIMEOUT 30 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${prefix}/runtime-${api}.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT EXISTS "${handshake}" OR NOT EXISTS "${screenshot}")
        message(FATAL_ERROR "The relocated sample runtime failed on ${api} (${result}). See ${prefix}/runtime-${api}.log")
    endif()
    file(READ "${handshake}" data)
    string(JSON backend GET "${data}" actual_backend)
    string(JSON host GET "${data}" host)
    string(JSON active GET "${data}" active root)
    if (NOT backend STREQUAL api OR NOT host STREQUAL "runtime" OR NOT active STREQUAL "fixture/scene-a")
        message(FATAL_ERROR "The relocated runtime did not render the cooked scene. See ${handshake}")
    endif()
endforeach()

set(ENV{PHLOSION_VULKAN_SHADER_DIR} "${prefix}/explicit-missing-shaders")
execute_process(
    COMMAND "${prefix}/PhlosionQtEditor.exe" --renderer=vulkan --hidden --viewport-size=640x360 --frames=1
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 25 RESULT_VARIABLE result ERROR_VARIABLE errors)
if (NOT result STREQUAL "1" OR NOT errors MATCHES "explicit-missing-shaders")
    message(FATAL_ERROR "The relocated Vulkan editor ignored an explicit shader override (${result}).")
endif()
