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
file(REMOVE "${report}" "${unfinished}" "${cancelled}")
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
