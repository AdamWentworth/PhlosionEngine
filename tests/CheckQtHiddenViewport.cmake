cmake_minimum_required(VERSION 3.22)

set(game_timeout 45)
set(scene_timeout 30)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    # Software Vulkan needs a longer startup budget for hidden captures.
    set(game_timeout 120)
    set(scene_timeout 60)
endif()

file(MAKE_DIRECTORY "${TEST_ROOT}")
set(screenshot "${TEST_ROOT}/game.png")
set(saved_viewport "${TEST_ROOT}/saved viewport.png")
set(metrics "${TEST_ROOT}/metrics.json")
file(REMOVE "${screenshot}" "${saved_viewport}" "${metrics}")
string(RANDOM LENGTH 12 profile_id)
set(profile "${TEST_ROOT}/state-${profile_id}")
set(rejected_capture "${TEST_ROOT}/rejected.png")
file(REMOVE "${rejected_capture}")
execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" --hidden --frames=3
        "--capture-viewport=${rejected_capture}" --capture-viewport-frame=3
    TIMEOUT 10 RESULT_VARIABLE rejected OUTPUT_QUIET ERROR_VARIABLE rejection)
if (NOT rejected STREQUAL "1" OR NOT rejection MATCHES "--capture-viewport-frame requires" OR EXISTS "${rejected_capture}")
    message(FATAL_ERROR "The editor did not reject a viewport capture past its last frame: ${rejection}")
endif()

set(ENV{QT_SCALE_FACTOR} "1.5")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${screenshot}")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "3")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_DEFER} "0")

execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}"
        --hidden --viewport-size=756x480 --game-aspect=21:9
        --game-preview=fixture/marker-playback --play-game-preview --fixed-delta=0.016666667
        --open-scene-at=5:fixture/alternate --frames=8
        "--state-directory=${profile}" "--metrics-output=${metrics}" "--capture-viewport=${saved_viewport}"
        --capture-viewport-frame=2
    TIMEOUT ${game_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
file(WRITE "${TEST_ROOT}/editor.log" "${output}\n${errors}")
if (NOT result STREQUAL "0" OR NOT EXISTS "${metrics}" OR NOT EXISTS "${screenshot}" OR NOT EXISTS "${saved_viewport}")
    message(FATAL_ERROR "Hidden Qt viewport failed (${result}). See ${TEST_ROOT}/editor.log")
endif()
if (EXISTS "${profile}" OR NOT output MATCHES "size=756x324 frame=3" OR
    NOT output MATCHES "\\[Qt Capture\\] size=756x324 frame=2" OR
    NOT output MATCHES "opened=fixture/alternate after-frame=5")
    message(FATAL_ERROR "Hidden Game capture or scene switch failed. See ${TEST_ROOT}/editor.log")
endif()
file(READ "${saved_viewport}" header LIMIT 24 HEX)
if (NOT header STREQUAL "89504e470d0a1a0a0000000d49484452000002f400000144")
    message(FATAL_ERROR "Saving the native viewport did not produce a PNG at its physical Game size.")
endif()

file(READ "${metrics}" data)
function(check_startup json expected_view expected_width expected_height)
    string(JSON view GET "${json}" startup first_present view)
    string(JSON scene GET "${json}" startup first_present scene)
    string(JSON width GET "${json}" startup first_present width)
    string(JSON height GET "${json}" startup first_present height)
    string(JSON first_present GET "${json}" startup first_present elapsed_ms)
    if (NOT view STREQUAL expected_view OR NOT scene STREQUAL "fixture/scene" OR
        NOT width EQUAL expected_width OR NOT height EQUAL expected_height OR first_present LESS_EQUAL 0)
        message(FATAL_ERROR "Unexpected timing or context for the first submitted frame (${view}, ${scene}, ${width}x${height}).")
    endif()
    foreach(key project_open_ms project_runtime_open_ms workspace_setup_ms renderer_init_ms scene_prewarm_ms)
        string(JSON value GET "${json}" startup ${key})
        if (value LESS 0 OR value GREATER first_present)
            message(FATAL_ERROR "Invalid startup timing for ${key}: ${value} ms.")
        endif()
    endforeach()
    string(JSON game_type TYPE "${json}" startup game_preview_start_ms)
    if (expected_view STREQUAL "Game")
        string(JSON game_ms GET "${json}" startup game_preview_start_ms)
        if (NOT game_type STREQUAL "NUMBER" OR game_ms LESS 0 OR game_ms GREATER first_present)
            message(FATAL_ERROR "The Game startup did not report a valid preview setup time.")
        endif()
    elseif (NOT game_type STREQUAL "NULL")
        message(FATAL_ERROR "The Scene startup incorrectly reported a Game preview setup time.")
    endif()
endfunction()

check_startup("${data}" "Game" 756 324)
string(JSON hidden GET "${data}" capture hidden)
string(JSON host GET "${data}" capture host)
string(JSON frames GET "${data}" capture frames)
string(JSON captured_frame GET "${data}" capture viewport_capture_frame)
string(JSON scene GET "${data}" capture scene)
string(JSON width GET "${data}" capture viewport_width)
string(JSON height GET "${data}" capture viewport_height)
if (NOT hidden OR NOT host STREQUAL "qt" OR NOT frames EQUAL 8 OR NOT captured_frame EQUAL 2 OR
    NOT scene STREQUAL "fixture/alternate" OR NOT width EQUAL 756 OR NOT height EQUAL 480)
    message(FATAL_ERROR "Hidden viewport metrics report an unexpected scene or size. See ${metrics}")
endif()

string(JSON project_scene GET "${data}" project active_scene id)
string(JSON scenes LENGTH "${data}" project editor_contents scenes)
string(JSON objects LENGTH "${data}" project editor_contents layout_objects)
string(JSON triangles GET "${data}" project visible_triangles)
string(JSON indexed_draws GET "${data}" renderer last_frame_stats indexed_opaque_draws)
if (NOT project_scene STREQUAL "fixture/alternate" OR NOT scenes EQUAL 2 OR
    objects LESS 1 OR triangles LESS 1 OR indexed_draws LESS 0)
    message(FATAL_ERROR "Hidden scene metrics did not include project and renderer details. See ${metrics}")
endif()

set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "")
set(camera_metrics "${TEST_ROOT}/camera.json")
file(REMOVE "${camera_metrics}")
execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}" --hidden --frames=3
        --viewport-size=640x360 --scene-camera-position=3,4,6 --scene-camera-target=0,1,-2 --select-object=marker
        --reload-scene-at=1 "--metrics-output=${camera_metrics}"
    TIMEOUT ${scene_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT EXISTS "${camera_metrics}" OR
    NOT output MATCHES "reloaded=fixture/scene after-frame=1")
    message(FATAL_ERROR "Reloading the Scene with an explicit camera failed (${result}).\n${output}\n${errors}")
endif()
file(READ "${camera_metrics}" camera_data)
check_startup("${camera_data}" "Scene" 640 360)
string(JSON view GET "${camera_data}" capture view)
string(JSON selected GET "${camera_data}" capture selection 0)
string(JSON camera_width GET "${camera_data}" capture viewport_width)
string(JSON camera_height GET "${camera_data}" capture viewport_height)
if (NOT camera_width EQUAL 640 OR NOT camera_height EQUAL 360)
    message(FATAL_ERROR "The 640x360 viewport changed size at fractional DPI. See ${camera_metrics}")
endif()
if (NOT selected STREQUAL "marker")
    message(FATAL_ERROR "The requested Scene object was not selected. See ${camera_metrics}")
endif()
set(expected_position 3 4 6)
set(expected_target 0 1 -2)
foreach(axis RANGE 0 2)
    string(JSON position GET "${camera_data}" capture camera position ${axis})
    string(JSON target GET "${camera_data}" capture camera target ${axis})
    list(GET expected_position ${axis} position_at_axis)
    list(GET expected_target ${axis} target_at_axis)
    if (NOT view STREQUAL "Scene" OR NOT position EQUAL position_at_axis OR NOT target EQUAL target_at_axis)
        message(FATAL_ERROR "The requested Scene pose did not reach the rendered frame. See ${camera_metrics}")
    endif()
endforeach()

set(framed_metrics "${TEST_ROOT}/framed.json")
set(framed_sequence "${TEST_ROOT}/framed-sequence-${profile_id}")
file(REMOVE "${framed_metrics}")
execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}" --hidden --frames=3
        --viewport-size=640x360 --select-object=marker --select-object=board --frame-selection "--metrics-output=${framed_metrics}"
        "--capture-viewport-sequence=${framed_sequence}" --capture-viewport-frame=1
    TIMEOUT ${scene_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE sequence_log ERROR_VARIABLE errors)
if (NOT result STREQUAL "0" OR NOT EXISTS "${framed_metrics}")
    message(FATAL_ERROR "Could not frame and capture the requested Scene objects (${result}).\n${errors}")
endif()
file(GLOB captured RELATIVE "${framed_sequence}" "${framed_sequence}/*.png")
if (NOT captured STREQUAL "frame-000001.png;frame-000002.png")
    message(FATAL_ERROR "The viewport sequence must contain exactly frames 1 and 2. Found ${captured}.")
endif()
foreach(png IN LISTS captured)
    file(READ "${framed_sequence}/${png}" header LIMIT 24 HEX)
    if (NOT header STREQUAL "89504e470d0a1a0a0000000d494844520000028000000168" OR NOT sequence_log MATCHES "${png}")
        message(FATAL_ERROR "Missing camera receipt or expected PNG dimensions for ${png}.")
    endif()
endforeach()
file(READ "${framed_metrics}" framed_data)
string(JSON framed_camera GET "${framed_data}" capture camera target)
string(JSON framed_selection GET "${framed_data}" capture selection 0)
string(JSON framed_second GET "${framed_data}" capture selection 1)
string(JSON explicit_camera GET "${camera_data}" capture camera target)
if (NOT framed_selection STREQUAL "board" OR NOT framed_second STREQUAL "marker" OR
    framed_camera STREQUAL explicit_camera)
    message(FATAL_ERROR "The Scene camera did not frame the selected object. See ${framed_metrics}")
endif()
