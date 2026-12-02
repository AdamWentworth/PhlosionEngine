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
        --open-scene-at=4:fixture/alternate --open-scene-at=6:fixture/scene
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
    NOT output MATCHES "opened=fixture/alternate after-frame=4" OR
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
