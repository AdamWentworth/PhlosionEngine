cmake_minimum_required(VERSION 3.22)

set(recording_timeout 45)
set(launch_timeout 25)
if (NOT CMAKE_HOST_WIN32)
    set(recording_timeout 65)
    set(launch_timeout 65)
endif()

file(MAKE_DIRECTORY "${TEST_ROOT}")
set(report "${TEST_ROOT}/recordings/game report.json")
set(unfinished "${TEST_ROOT}/unfinished.json")
set(cancelled "${TEST_ROOT}/cancelled.json")
set(transition "${TEST_ROOT}/recordings/scene transition.json")
file(REMOVE "${report}" "${unfinished}" "${cancelled}" "${transition}")
set(arguments "${EDITOR}" "--project=${PROJECT}" "--renderer=${API}"
    "--state-directory=${TEST_ROOT}/state" --fixed-delta=0.001)

execute_process(
    COMMAND ${arguments} --stats --game-preview=fixture/marker-playback --play-game-preview
        --frames=10000 --exit-after-performance-recording --record-performance-at=2 --record-performance-seconds=0.15
        --record-performance-warmup-seconds=0.04 "--performance-output=${report}"
    TIMEOUT "${recording_timeout}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
file(WRITE "${TEST_ROOT}/record.log" "${output}\n${errors}")
if (NOT result STREQUAL "0" OR NOT EXISTS "${report}")
    message(FATAL_ERROR "Qt performance recording failed (${result}). See ${TEST_ROOT}/record.log")
endif()
file(READ "${report}" data)
string(JSON schema GET "${data}" schema)
string(JSON host GET "${data}" context host)
string(JSON backend GET "${data}" context backend)
string(JSON view GET "${data}" context view)
string(JSON scenario GET "${data}" context scenario)
string(JSON warmup GET "${data}" warmup_seconds)
string(JSON duration GET "${data}" recorded_seconds)
string(JSON samples GET "${data}" frame samples)
string(JSON frame_count LENGTH "${data}" frames)
string(JSON mean GET "${data}" frame mean_ms)
string(JSON p50 GET "${data}" frame p50_ms)
string(JSON p95 GET "${data}" frame p95_ms)
string(JSON p99 GET "${data}" frame p99_ms)
string(JSON worst GET "${data}" frame max_ms)
string(JSON gpu_samples GET "${data}" gpu samples)
string(JSON camera LENGTH "${data}" starting_setup camera_position)
string(JSON startup_ms GET "${data}" startup first_present elapsed_ms)
string(JSON startup_view GET "${data}" startup first_present view)
string(JSON startup_scene GET "${data}" startup first_present scene)
string(JSON catalog_ms GET "${data}" startup content_catalog discovery_ms)
string(JSON catalog_total GET "${data}" startup content_catalog total_assets)
string(JSON game_init GET "${data}" last_game_preparation initialize_ms)
string(JSON game_select GET "${data}" last_game_preparation select_ms)
string(JSON game_prepare GET "${data}" last_game_preparation prepare_ms)
string(JSON game_total GET "${data}" startup game_preview_start_ms)
string(JSON game_scene GET "${data}" last_game_preparation scene)
string(JSON game_scenario GET "${data}" last_game_preparation scenario)
if (game_init LESS 0 OR game_select LESS 0 OR game_prepare LESS game_init OR game_prepare GREATER game_total OR
    NOT game_scene STREQUAL startup_scene OR NOT game_scenario STREQUAL scenario)
    message(FATAL_ERROR "The recording omitted or misidentified the Game preparation timing. See ${report}")
endif()
if (API STREQUAL "d3d12")
    set(startup_shaders 0)
    foreach(field IN ITEMS prepared_hits writable_hits source_compile_attempts)
        string(JSON startup_count GET "${data}" startup d3d12_shaders ${field})
        string(JSON game_count GET "${data}" last_game_preparation d3d12_shaders ${field})
        if (NOT startup_count MATCHES "^[0-9]+$" OR NOT game_count MATCHES "^[0-9]+$" OR game_count GREATER startup_count)
            message(FATAL_ERROR "Invalid D3D12 shader count for ${field}. See ${report}")
        endif()
        math(EXPR startup_shaders "${startup_shaders} + ${startup_count}")
    endforeach()
    if (startup_shaders EQUAL 0)
        message(FATAL_ERROR "No D3D12 startup shader work was recorded. See ${report}")
    endif()
else()
    string(JSON ignored ERROR_VARIABLE missing TYPE "${data}" startup d3d12_shaders)
    if (NOT missing MATCHES "not found")
        message(FATAL_ERROR "Non-D3D12 startup included D3D12 counts. See ${report}")
    endif()
endif()
if (startup_ms LESS_EQUAL 0 OR NOT startup_view STREQUAL "Game" OR NOT startup_scene STREQUAL "fixture/scene" OR
    catalog_ms LESS 0 OR catalog_total LESS 1)
    message(FATAL_ERROR "The recording omitted the first viewport frame or catalog timing. See ${report}")
endif()
if (NOT schema STREQUAL "phlosion-performance-recording-v1" OR NOT host STREQUAL "qt" OR
    NOT backend STREQUAL API OR NOT view STREQUAL "Game" OR NOT scenario STREQUAL "fixture/marker-playback" OR
    NOT warmup EQUAL 0.04 OR duration LESS 0.15 OR NOT samples EQUAL frame_count OR
    samples LESS 1 OR mean LESS 2 OR p50 LESS_EQUAL 0 OR p95 LESS p50 OR p99 LESS p95 OR worst LESS p99 OR
    gpu_samples LESS 1 OR gpu_samples GREATER samples OR NOT camera EQUAL 3)
    message(FATAL_ERROR "Incorrect recording metadata or frame data. See ${report}")
endif()

execute_process(
    COMMAND ${arguments} --frames=1 --record-performance-at=0 --record-performance-seconds=2
        "--performance-output=${unfinished}"
    TIMEOUT "${launch_timeout}" RESULT_VARIABLE result ERROR_VARIABLE errors)
if (NOT result STREQUAL "1" OR EXISTS "${unfinished}" OR
    NOT errors MATCHES "before completing its performance recording")
    message(FATAL_ERROR "An incomplete recording did not fail cleanly (${result}).\n${errors}")
endif()

execute_process(
    COMMAND ${arguments} --frames=12 --record-performance-at=1 --record-performance-seconds=15
        --open-scene-at=5:fixture/alternate "--performance-output=${cancelled}"
    TIMEOUT "${launch_timeout}" RESULT_VARIABLE result ERROR_VARIABLE errors)
if (NOT result STREQUAL "1" OR EXISTS "${cancelled}" OR
    NOT errors MATCHES "viewport context changed")
    message(FATAL_ERROR "Scene switching did not discard the recording (${result}).\n${errors}")
endif()

execute_process(
    COMMAND ${arguments} --frames=120 --open-scene-at=8:fixture/alternate
        --record-performance-at=12 --record-performance-seconds=0.15 --record-performance-warmup-seconds=0.04
        "--performance-output=${transition}"
    TIMEOUT "${recording_timeout}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
file(WRITE "${TEST_ROOT}/transition.log" "${output}\n${errors}")
if (NOT result STREQUAL "0" OR NOT EXISTS "${transition}")
    message(FATAL_ERROR "Recording after a scene transition failed (${result}). See ${TEST_ROOT}/transition.log")
endif()
file(READ "${transition}" data)
string(JSON startup_scene GET "${data}" startup first_present scene)
string(JSON active_scene GET "${data}" context scene)
string(JSON opened_scene GET "${data}" last_scene_open scene)
string(JSON scene_ms GET "${data}" last_scene_open first_present_ms)
if (NOT startup_scene STREQUAL "fixture/scene" OR NOT active_scene STREQUAL "fixture/alternate" OR
    NOT opened_scene STREQUAL active_scene OR scene_ms LESS_EQUAL 0)
    message(FATAL_ERROR "The recording lost its startup context or most recent scene change. See ${transition}")
endif()
