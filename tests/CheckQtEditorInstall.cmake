cmake_minimum_required(VERSION 3.22)

string(RANDOM LENGTH 12 suffix)
set(staged "${TEST_ROOT}/staged-editor-${suffix}")
set(prefix "${TEST_ROOT}/relocated editor-${suffix}")
set(cwd "${TEST_ROOT}/isolated-cwd")
if (NOT DEFINED INSTALL_BIN)
    set(INSTALL_BIN ".")
endif()
set(bin "${prefix}/${INSTALL_BIN}")
set(apis vulkan)
set(render_timeout 90)
set(cook_timeout 100)
set(install_options --strip)
if (CMAKE_HOST_WIN32)
    set(apis d3d12 vulkan)
    set(render_timeout 45)
    set(cook_timeout 30)
    set(install_options)
    set(executable_suffix ".exe")
    set(plugin "${bin}/PublicAssetFixtureEditorPlugin.dll")
else()
    set(executable_suffix "")
    set(plugin "${bin}/libPublicAssetFixtureEditorPlugin.so")
endif()
set(editor "${bin}/PhlosionQtEditor${executable_suffix}")
set(scene_edit "${bin}/PhlosionSceneEdit${executable_suffix}")
set(forge "${bin}/PhlosionForge${executable_suffix}")
set(cooker "${bin}/PublicAssetFixtureCook${executable_suffix}")
set(runtime "${bin}/PublicAssetFixtureRuntime${executable_suffix}")
set(project "${bin}/PublicAssetFixture.phlosion.project.json")
file(MAKE_DIRECTORY "${TEST_ROOT}" "${cwd}")
foreach(component IN ITEMS QtEditor QtEditorSample)
    execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_ROOT}"
        --config "${CONFIGURATION}" --prefix "${staged}" --component "${component}" ${install_options}
        TIMEOUT 40 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "0")
        message(FATAL_ERROR "Installing ${component} failed (${result}).\n${output}\n${errors}")
    endif()
endforeach()
file(RENAME "${staged}" "${prefix}")
if (CMAKE_HOST_WIN32)
    if (NOT EXISTS "${bin}/platforms/qwindows.dll" AND NOT EXISTS "${bin}/platforms/qwindowsd.dll")
        message(FATAL_ERROR "The staged editor is missing the Windows Qt platform plugin.")
    endif()
    set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
    set(ENV{QT_QPA_PLATFORM} "windows")
    execute_process(COMMAND "${bin}/PhlosionShaderCook.exe" --help WORKING_DIRECTORY "${cwd}"
        TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "0" OR NOT output MATCHES "--verify")
        message(FATAL_ERROR "The relocated shader cooker could not start (${result}).\n${output}\n${errors}")
    endif()
else()
    if (NOT EXISTS "${bin}/qt.conf" OR NOT EXISTS "${prefix}/plugins/platforms/libqxcb.so" OR
        NOT EXISTS "${prefix}/plugins/platforms/libqoffscreen.so")
        message(FATAL_ERROR "The staged editor is missing its Qt Linux platform configuration or plugins.")
    endif()
    unset(ENV{LD_LIBRARY_PATH})
    set(ENV{QT_QPA_PLATFORM} "offscreen")
endif()
if (NOT EXISTS "${bin}/shaders/vulkan/debug.vert.spv" OR NOT EXISTS "${plugin}" OR
    NOT EXISTS "${project}" OR NOT EXISTS "${cooker}" OR NOT EXISTS "${runtime}")
    message(FATAL_ERROR "The staged editor is missing its shaders or sample files.")
endif()

unset(ENV{QT_PLUGIN_PATH})
unset(ENV{QT_QPA_PLATFORM_PLUGIN_PATH})
execute_process(
    COMMAND "${editor}" --help
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT output MATCHES "--viewport-size")
    message(FATAL_ERROR "The relocated Qt editor could not start (${result}).\n${output}\n${errors}")
endif()

execute_process(
    COMMAND "${scene_edit}" "--project=${project}"
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT output MATCHES "phlosion-scene-edit-report-v1" OR NOT output MATCHES "\"id\":\"marker\"")
    message(FATAL_ERROR "The relocated scene editor could not inspect the sample (${result}).\n${output}\n${errors}")
endif()

execute_process(
    COMMAND "${forge}" --help
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT output MATCHES "inspect-static" OR NOT output MATCHES "reimport-static")
    message(FATAL_ERROR "The relocated Forge CLI could not start (${result}).\n${output}\n${errors}")
endif()

set(cooked "${TEST_ROOT}/cooked sample-${suffix}")
execute_process(
    COMMAND "${cooker}" "${project}" "${cooked}"
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT EXISTS "${cooked}/fixture/scene-a.phscene")
    message(FATAL_ERROR "The relocated sample could not cook its scene (${result}).\n${output}\n${errors}")
endif()

file(READ "${project}" startup_only)
string(JSON startup_only SET "${startup_only}" cook_and_play supports_scene_selection false)
file(WRITE "${bin}/StartupOnly.phlosion.project.json" "${startup_only}")
set(ENV{PHLOSION_VULKAN_SHADER_DIR} "${prefix}/explicit-missing-shaders")
foreach(action IN ITEMS cook-and-capture cook-scene-to)
    set(invalid "${prefix}/invalid-${action}")
    execute_process(
        COMMAND "${editor}" "--project=${bin}/StartupOnly.phlosion.project.json"
            --renderer=vulkan --scene=fixture/alternate --hidden --viewport-size=640x360 --frames=2
            "--${action}=${invalid}"
        WORKING_DIRECTORY "${cwd}"
        TIMEOUT 25 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "1" OR NOT errors MATCHES "active scene cannot start Cook & Play" OR
        EXISTS "${invalid}" OR EXISTS "${invalid}.json" OR EXISTS "${invalid}.png")
        message(FATAL_ERROR "Startup-only ${action} should reject a different scene before rendering (${result}).\n${output}\n${errors}")
    endif()
endforeach()
if (NOT CHECK_RENDERS)
    return()
endif()
if (NOT CMAKE_HOST_WIN32)
    set(ENV{QT_QPA_PLATFORM} "xcb")
    set(ENV{SDL_VIDEODRIVER} "x11")
endif()

set(script "${prefix}/suppress-marker.json")
file(WRITE "${script}" [=[
{
    "schema": "phlosion-scene-transform-script-v1",
    "project_id": "phlosion-public-asset-fixture",
    "scene_id": "fixture/alternate",
    "steps": [
        {"frame": 0, "op": "expect", "object": "marker", "suppressed": false},
        {"frame": 1, "op": "apply", "object": "marker", "suppressed": true}
    ]
}
]=])
execute_process(
    COMMAND "${scene_edit}" "--project=${project}"
        --scene=fixture/alternate "--script=${script}" --write
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0")
    message(FATAL_ERROR "The relocated scene editor could not save the alternate sample (${result}).\n${output}\n${errors}")
endif()

set(ENV{PHLOSION_VULKAN_SHADER_DIR} "")
unset(ENV{PHLOSION_PREPARED_SHADER_DIR})
unset(ENV{PHLOSION_REQUIRE_PREPARED_SHADERS})
set(shader_recipes "${prefix}/shader recipes")
foreach(api IN LISTS apis)
    if (api STREQUAL "d3d12")
        set(ENV{PHLOSION_SHADER_RECIPE_DIR} "${shader_recipes}")
    endif()
    set(metrics "${prefix}/${api}-metrics.json")
    set(screenshot "${prefix}/${api}.png")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${screenshot}")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "2")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_DEFER} "0")
    execute_process(
        COMMAND "${editor}" "--renderer=${api}" --hidden --viewport-size=640x360
            --frames=5 "--state-directory=${prefix}/profile" "--metrics-output=${metrics}"
        WORKING_DIRECTORY "${cwd}"
        TIMEOUT ${render_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    unset(ENV{PHLOSION_SHADER_RECIPE_DIR})
    file(WRITE "${prefix}/${api}.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT EXISTS "${metrics}" OR NOT EXISTS "${screenshot}")
        message(FATAL_ERROR "The relocated editor failed on ${api} (${result}). See ${prefix}/${api}.log")
    endif()
    file(READ "${metrics}" data)
    string(JSON backend GET "${data}" renderer backend)
    string(JSON project_id GET "${data}" project id)
    if (NOT backend STREQUAL api OR NOT project_id STREQUAL "phlosion-public-asset-fixture" OR
        NOT output MATCHES "size=640x360 frame=2")
        message(FATAL_ERROR "The relocated editor did not render its sample on ${api}. See ${prefix}/${api}.log")
    endif()

    set(capture "${prefix}/runtime-${api}")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "")
    execute_process(
        COMMAND "${editor}" "--renderer=${api}" --hidden --viewport-size=640x360
            --frames=3 --open-scene-at=1:fixture/alternate "--cook-and-capture=${capture}"
            "--state-directory=${prefix}/profile"
        WORKING_DIRECTORY "${cwd}"
        TIMEOUT ${cook_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${capture}.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT EXISTS "${capture}.json" OR NOT EXISTS "${capture}.png" OR
        NOT output MATCHES "opened=fixture/alternate after-frame=1" OR NOT output MATCHES "size=640x360 frame=2")
        message(FATAL_ERROR "Relocated Qt Cook & Play failed on ${api} (${result}). See ${capture}.log")
    endif()
    file(READ "${capture}.json" data)
    string(JSON backend GET "${data}" actual_backend)
    string(JSON host GET "${data}" host)
    string(JSON active GET "${data}" active root)
    string(JSON marker ERROR_VARIABLE marker_error TYPE "${data}" objects marker)
    if (NOT backend STREQUAL api OR NOT host STREQUAL "runtime" OR NOT active STREQUAL "fixture/scene-b" OR
        NOT marker_error MATCHES "not found")
        message(FATAL_ERROR "The relocated runtime did not render the saved alternate scene. See ${capture}.json")
    endif()
endforeach()

list(GET apis 0 renderer)
set(export "${TEST_ROOT}/exported sample-${suffix}")
execute_process(
    COMMAND "${editor}" "--renderer=${renderer}" --scene=fixture/alternate --hidden --viewport-size=640x360
        --frames=3 "--cook-scene-to=${export}" "--state-directory=${prefix}/profile"
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT "${cook_timeout}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
file(WRITE "${prefix}/export.log" "${output}\n${errors}")
if (NOT result STREQUAL "0" OR NOT EXISTS "${export}/phlosion-cook.json")
    message(FATAL_ERROR "The relocated editor could not export a package (${result}). See ${prefix}/export.log")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY --unset=WAYLAND_DISPLAY
        "QT_QPA_PLATFORM=unused-platform" "${editor}" "--verify-cook=${export}"
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT output MATCHES [["matches":true]] OR
    NOT output MATCHES [["scene_id":"fixture/alternate"]])
    message(FATAL_ERROR "Headless verification from the relocated editor failed (${result}).\n${output}\n${errors}")
endif()

if (CMAKE_HOST_WIN32)
    set(prepared "${bin}/.phlosion/shaders")
    set(ENV{PHLOSION_SHADER_CACHE_DIR} "${prefix}/shader-cook-cache")
    execute_process(COMMAND "${bin}/PhlosionShaderCook.exe" "${shader_recipes}" "${prepared}"
        WORKING_DIRECTORY "${cwd}" TIMEOUT 70 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "0")
        message(FATAL_ERROR "The relocated shader cooker could not prepare the sample (${result}).\n${output}\n${errors}")
    endif()
    execute_process(COMMAND "${bin}/PhlosionShaderCook.exe" --verify "${shader_recipes}" "${prepared}"
        WORKING_DIRECTORY "${cwd}" TIMEOUT 20 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "0" OR NOT output MATCHES "phlosion-prepared-hlsl-check-v1")
        message(FATAL_ERROR "The sample shader package did not verify (${result}).\n${output}\n${errors}")
    endif()

    set(ENV{PHLOSION_SHADER_CACHE_DIR} "${prefix}/strict-launch-cache")
    set(ENV{PHLOSION_REQUIRE_PREPARED_SHADERS} "1")
    set(prepared_metrics "${prefix}/prepared-d3d12.json")
    execute_process(COMMAND "${editor}" "--project=${project}" --renderer=d3d12 --hidden --viewport-size=640x360
        --frames=5 "--state-directory=${prefix}/strict-profile" "--metrics-output=${prepared_metrics}"
        WORKING_DIRECTORY "${cwd}" TIMEOUT ${render_timeout}
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    unset(ENV{PHLOSION_REQUIRE_PREPARED_SHADERS})
    if (NOT result STREQUAL "0" OR NOT EXISTS "${prepared_metrics}")
        message(FATAL_ERROR "The relocated editor did not use the sample shader package (${result}).\n${output}\n${errors}")
    endif()
    file(READ "${prepared_metrics}" data)
    string(JSON prepared_hits GET "${data}" startup d3d12_shaders prepared_hits)
    string(JSON compiler_attempts GET "${data}" startup d3d12_shaders source_compile_attempts)
    if (prepared_hits LESS 1 OR NOT compiler_attempts EQUAL 0)
        message(FATAL_ERROR "The relocated editor compiled shaders instead of using the project package.")
    endif()
endif()

set(ENV{PHLOSION_VULKAN_SHADER_DIR} "${prefix}/explicit-missing-shaders")
execute_process(
    COMMAND "${editor}" --renderer=vulkan --hidden --viewport-size=640x360 --frames=1
    WORKING_DIRECTORY "${cwd}"
    TIMEOUT 25 RESULT_VARIABLE result ERROR_VARIABLE errors)
if (NOT result STREQUAL "1" OR NOT errors MATCHES "explicit-missing-shaders")
    message(FATAL_ERROR "The relocated Vulkan editor ignored an explicit shader override (${result}).")
endif()
