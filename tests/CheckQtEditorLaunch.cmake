cmake_minimum_required(VERSION 3.22)

file(MAKE_DIRECTORY "${TEST_ROOT}")
set(handshake "${TEST_ROOT}/scene.json")
set(screenshot "${TEST_ROOT}/game.png")
set(metrics "${TEST_ROOT}/timing output/scene.json")
file(REMOVE "${handshake}" "${screenshot}" "${metrics}")
if (API STREQUAL "d3d12")
    set(ENV{QT_SCALE_FACTOR} "1")
    set(aspect_width 16)
else()
    set(ENV{QT_SCALE_FACTOR} "1.5")
    set(ENV{PHLOSION_SHADER_PREPARATION_TRACE} "1")
    set(aspect_width 21)
endif()

string(RANDOM LENGTH 12 profile_suffix)
set(profile "${TEST_ROOT}/profile-${profile_suffix}")
execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}" --scene=fixture/alternate
        --frames=1 "--state-directory=${profile}"
    TIMEOUT 30
    RESULT_VARIABLE baseline_result OUTPUT_VARIABLE baseline ERROR_VARIABLE baseline_errors)
if (NOT baseline_result STREQUAL "0" OR NOT baseline MATCHES "renderer=${API} pixels=([0-9]+)x([0-9]+)")
    message(FATAL_ERROR "Qt did not report its Scene drawable (${baseline_result}).\n${baseline_errors}")
endif()
set(initial_width "${CMAKE_MATCH_1}")
set(initial_height "${CMAKE_MATCH_2}")

set(ENV{PHLOSION_FIXTURE_HANDSHAKE} "${handshake}")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${screenshot}")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "2")
execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}"
        --scene=fixture/alternate --game-preview=fixture/marker-playback --play-game-preview
        "--game-aspect=${aspect_width}:9" --fixed-delta=0.016666667 --frames=8
        --reload-scene-at=4 --open-scene-at=6:fixture/scene
        "--state-directory=${profile}" "--metrics-output=${metrics}" --metrics-warmup-samples=3
    TIMEOUT 90
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors)
file(WRITE "${TEST_ROOT}/stdout.log" "${output}")
file(WRITE "${TEST_ROOT}/stderr.log" "${errors}")
if (NOT result STREQUAL "0")
    message(FATAL_ERROR "Qt launch failed (${result}). See ${TEST_ROOT}/stdout.log\n${errors}")
endif()
if (EXISTS "${profile}")
    message(FATAL_ERROR "The bounded launch wrote to its workspace profile")
endif()
if (NOT output MATCHES "preview=fixture/marker-playback scene=fixture/alternate" OR
    NOT output MATCHES "reloaded=fixture/alternate after-frame=4" OR
    NOT output MATCHES "opened=fixture/scene after-frame=6")
    message(FATAL_ERROR "Qt did not play and switch scenes as requested. See ${TEST_ROOT}/stdout.log")
endif()
if (NOT EXISTS "${screenshot}" OR NOT output MATCHES "size=([0-9]+)x([0-9]+) frame=2")
    message(FATAL_ERROR "Qt did not capture the requested Game frame. See ${TEST_ROOT}/stdout.log")
endif()
set(game_width "${CMAKE_MATCH_1}")
set(game_height "${CMAKE_MATCH_2}")
math(EXPR aspect_error "${CMAKE_MATCH_1} * 9 - ${CMAKE_MATCH_2} * ${aspect_width}")
math(EXPR tolerance "2 * ${aspect_width}")
if (aspect_error GREATER tolerance OR aspect_error LESS "-${tolerance}")
    message(FATAL_ERROR "Game capture ${CMAKE_MATCH_1}x${CMAKE_MATCH_2} does not fit ${aspect_width}:9")
endif()
string(REGEX MATCH "renderer=${API} pixels=[0-9]+x[0-9]+" startup_surface "${output}")
if (NOT startup_surface STREQUAL "renderer=${API} pixels=${game_width}x${game_height}")
    message(FATAL_ERROR "The editor resized the Game surface after startup. See ${TEST_ROOT}/stdout.log")
endif()
file(READ "${handshake}" scene)
string(JSON root GET "${scene}" active root)
string(JSON width GET "${scene}" surface width)
string(JSON height GET "${scene}" surface height)
if (NOT root STREQUAL "fixture/scene-a" OR NOT width EQUAL initial_width OR NOT height EQUAL initial_height)
    message(FATAL_ERROR "The new Scene did not render at the restored size. See ${TEST_ROOT}/scene.json")
endif()
if (API STREQUAL "vulkan" AND NOT output MATCHES "size=${initial_width}x${initial_height} pipelines=reused")
    message(FATAL_ERROR "Vulkan did not reuse compatible pipelines when restoring the Scene drawable. See ${TEST_ROOT}/stdout.log")
endif()

file(READ "${metrics}" timings)
string(JSON schema GET "${timings}" schema)
string(JSON host GET "${timings}" capture host)
string(JSON frames GET "${timings}" capture frames)
string(JSON measured_width GET "${timings}" capture viewport_width)
string(JSON measured_height GET "${timings}" capture viewport_height)
string(JSON backend GET "${timings}" renderer backend)
string(JSON all_samples GET "${timings}" renderer cpu_frame_all sample_count)
string(JSON steady_samples GET "${timings}" renderer cpu_frame_steady sample_count)
string(JSON gpu_samples GET "${timings}" renderer gpu_frame_steady sample_count)
if (NOT schema STREQUAL "phlosion-editor-baseline-metrics-v1" OR NOT host STREQUAL "qt" OR
    NOT backend STREQUAL API OR NOT frames EQUAL 8 OR NOT all_samples EQUAL 8 OR NOT steady_samples EQUAL 5 OR
    gpu_samples LESS 1 OR gpu_samples GREATER 5 OR
    NOT measured_width EQUAL initial_width OR NOT measured_height EQUAL initial_height)
    message(FATAL_ERROR "Qt reported incorrect metrics. See ${metrics}")
endif()

string(JSON scene_open_count LENGTH "${timings}" capture scene_opens)
if (NOT scene_open_count EQUAL 2)
    message(FATAL_ERROR "Expected both presented scene opens. See ${metrics}")
endif()
string(JSON reload_scene GET "${timings}" capture scene_opens 0 scene)
string(JSON reloaded GET "${timings}" capture scene_opens 0 reload)
string(JSON switched_scene GET "${timings}" capture scene_opens 1 scene)
string(JSON switched_reload GET "${timings}" capture scene_opens 1 reload)
if (NOT reload_scene STREQUAL "fixture/alternate" OR NOT reloaded OR
    NOT switched_scene STREQUAL "fixture/scene" OR switched_reload)
    message(FATAL_ERROR "Incorrect scene open and reload identities. See ${metrics}")
endif()
foreach(index RANGE 0 1)
    math(EXPR expected_present "5 + 2 * ${index}")
    string(JSON presented GET "${timings}" capture scene_opens ${index} presented_frame)
    string(JSON load_ms GET "${timings}" capture scene_opens ${index} open_ms)
    string(JSON prewarm_ms GET "${timings}" capture scene_opens ${index} prewarm_ms)
    string(JSON total_ms GET "${timings}" capture scene_opens ${index} first_present_ms)
    if (NOT presented EQUAL expected_present OR load_ms LESS_EQUAL 0 OR prewarm_ms LESS 0 OR
        total_ms LESS load_ms OR total_ms LESS prewarm_ms)
        message(FATAL_ERROR "Incorrect presented scene open timings. See ${metrics}")
    endif()
endforeach()

string(JSON asset_count LENGTH "${timings}" project editor_contents assets)
set(marker_id "")
if (asset_count GREATER 0)
    math(EXPR last_asset "${asset_count} - 1")
    foreach(index RANGE 0 ${last_asset})
        string(JSON id GET "${timings}" project editor_contents assets ${index} id)
        if (id MATCHES "^fixture/mesh/marker-")
            set(marker_id "${id}")
            string(JSON marker_path GET "${timings}" project editor_contents assets ${index} path)
            break()
        endif()
    endforeach()
endif()
if (marker_id STREQUAL "")
    message(FATAL_ERROR "Qt timing report did not include the public fixture marker")
endif()
set(asset_request "${marker_id}")
if (API STREQUAL "vulkan")
    set(asset_request "${marker_path}")
endif()

set(asset_metrics "${TEST_ROOT}/timing output/asset.json")
set(asset_png "${TEST_ROOT}/asset.png")
file(REMOVE "${asset_metrics}" "${asset_png}")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${asset_png}")
execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}" "--asset-preview=${asset_request}"
        --asset-preview-animation=bind --asset-preview-time=0 --asset-preview-back --asset-preview-elevation=30
        --asset-preview-zoom=2 --asset-preview-target-offset-y=0.25 --frames=3 "--state-directory=${profile}"
        "--metrics-output=${asset_metrics}"
    TIMEOUT 40 RESULT_VARIABLE asset_result OUTPUT_VARIABLE asset_log ERROR_VARIABLE asset_errors)
if (NOT asset_result STREQUAL "0" OR NOT EXISTS "${asset_png}" OR NOT asset_log MATCHES "frame=2")
    message(FATAL_ERROR "Qt asset capture failed (${asset_result}).\n${asset_log}\n${asset_errors}")
endif()
file(READ "${asset_metrics}" asset_document)
string(JSON observed_asset GET "${asset_document}" asset_preview id)
string(JSON observed_request GET "${asset_document}" capture requested_asset)
string(JSON preview_ready GET "${asset_document}" asset_preview ready)
string(JSON preview_triangles GET "${asset_document}" asset_preview triangle_count)
string(JSON camera_y GET "${asset_document}" asset_preview camera position 1)
string(JSON camera_z GET "${asset_document}" asset_preview camera position 2)
string(JSON target_y GET "${asset_document}" asset_preview camera target 1)
if (NOT observed_asset STREQUAL marker_id OR NOT observed_request STREQUAL asset_request OR
    NOT preview_ready OR preview_triangles LESS 1 OR
    camera_y LESS 1.659 OR camera_y GREATER 1.661 OR camera_z LESS -2.443 OR camera_z GREATER -2.442 OR
    NOT target_y EQUAL 0.25 OR EXISTS "${profile}")
    message(FATAL_ERROR "Qt reported the wrong asset preview. See ${asset_metrics}")
endif()

execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}" --asset-preview=missing/asset --frames=1
    TIMEOUT 20 RESULT_VARIABLE missing_result ERROR_VARIABLE missing_errors)
if (NOT missing_result STREQUAL "1" OR NOT missing_errors MATCHES "No previewable asset with ID or path missing/asset")
    message(FATAL_ERROR "Qt did not reject the missing asset (${missing_result}).\n${missing_errors}")
endif()
