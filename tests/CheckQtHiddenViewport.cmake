cmake_minimum_required(VERSION 3.22)

file(MAKE_DIRECTORY "${TEST_ROOT}")
set(screenshot "${TEST_ROOT}/game.png")
set(metrics "${TEST_ROOT}/metrics.json")
file(REMOVE "${screenshot}" "${metrics}")
string(RANDOM LENGTH 12 profile_id)
set(profile "${TEST_ROOT}/state-${profile_id}")
set(ENV{QT_SCALE_FACTOR} "1.5")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${screenshot}")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "2")
set(ENV{PHLOSION_BACKEND_SCREENSHOT_DEFER} "0")

execute_process(
    COMMAND "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}"
        --hidden --viewport-size=756x480 --game-aspect=21:9
        --game-preview=fixture/marker-playback --play-game-preview --fixed-delta=0.016666667
        --open-scene-at=5:fixture/alternate --frames=8
        "--state-directory=${profile}" "--metrics-output=${metrics}"
    TIMEOUT 45 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
file(WRITE "${TEST_ROOT}/editor.log" "${output}\n${errors}")
if (NOT result STREQUAL "0" OR NOT EXISTS "${metrics}" OR NOT EXISTS "${screenshot}")
    message(FATAL_ERROR "Hidden Qt viewport failed (${result}). See ${TEST_ROOT}/editor.log")
endif()
if (EXISTS "${profile}" OR NOT output MATCHES "size=756x324 frame=2" OR
    NOT output MATCHES "opened=fixture/alternate after-frame=5")
    message(FATAL_ERROR "Hidden Game capture or scene switch failed. See ${TEST_ROOT}/editor.log")
endif()

file(READ "${metrics}" data)
string(JSON hidden GET "${data}" capture hidden)
string(JSON host GET "${data}" capture host)
string(JSON frames GET "${data}" capture frames)
string(JSON scene GET "${data}" capture scene)
string(JSON width GET "${data}" capture viewport_width)
string(JSON height GET "${data}" capture viewport_height)
if (NOT hidden OR NOT host STREQUAL "qt" OR NOT frames EQUAL 8 OR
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
