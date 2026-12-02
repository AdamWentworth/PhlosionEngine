cmake_minimum_required(VERSION 3.22)

string(RANDOM LENGTH 12 run_id)
set(root "${TEST_ROOT}/Project with spaces ${run_id}")
set(working_dir "${root}/working directory/${CONFIG}")
set(exe_dir "${root}/standalone/${CONFIG}")
set(record "${working_dir}/launch-record.txt")
file(MAKE_DIRECTORY "${working_dir}" "${exe_dir}" "${root}/src" "${root}/modules")
file(WRITE "${root}/src/game.cpp" "// Watched gameplay source\n")
get_filename_component(module_name "${EDITOR_MODULE}" NAME)
set(module "${root}/modules/${module_name}")
set(suffix "")
set(launch_timeout 105)
if (CMAKE_HOST_WIN32)
    set(suffix ".exe")
    set(launch_timeout 55)
endif()
set(built_executable "${exe_dir}/built${suffix}")
file(COPY_FILE "${EDITOR_MODULE}" "${module}")
file(COPY_FILE "${PLAY_FIXTURE}" "${exe_dir}/direct${suffix}")
file(REMOVE "${built_executable}")
set(ENV{PHLOSION_PLAY_TEST_INHERITED} "inherited")
set(ENV{PHLOSION_PLAY_TEST_OVERRIDE} "parent")

set(profile [=[
    {
        "id":"direct",
        "group":"Game",
        "display_name":"Run Game",
        "working_directory":"working directory/{config}",
        "arguments":["--mode=fixture preview","name=\"two words\"",""],
        "environment":{"PHLOSION_PLAY_TEST_RENDERER":"{renderer}","PHLOSION_PLAY_TEST_OVERRIDE":"child value"}
    }
]=])
string(JSON profile SET "${profile}" executable "\"standalone/{config}/direct${suffix}\"")
string(JSON build SET "${profile}" id [["build"]])
string(JSON build SET "${build}" executable "\"standalone/{config}/built${suffix}\"")
string(JSON build SET "${build}" build_directory [["build"]])
string(JSON build SET "${build}" build_target [["BuildGame"]])
string(JSON failed SET "${profile}" id [["build-failed"]])
string(JSON failed SET "${failed}" build_directory [["build"]])
string(JSON failed SET "${failed}" build_target [["BrokenGame"]])

file(READ "${PROJECT}" descriptor)
string(JSON descriptor SET "${descriptor}" editor_plugin directory [["modules"]])
string(JSON descriptor SET "${descriptor}" play_configurations "[${profile},${build},${failed}]")
string(JSON descriptor SET "${descriptor}" gameplay_reload [=[
    {"build_directory":"build","target":"Gameplay","watch":["src"],"debounce_ms":250}
]=])
set(project "${root}/phlosion.project.json")
file(WRITE "${project}" "${descriptor}")
file(CONFIGURE OUTPUT "${root}/CMakeLists.txt" CONTENT [=[
cmake_minimum_required(VERSION 3.22)
project(StandaloneFixture NONE)
add_custom_target(BuildGame
    COMMAND "@CMAKE_COMMAND@" -E copy "@PLAY_FIXTURE@" "@built_executable@" VERBATIM)
add_custom_target(Gameplay
    COMMAND "@CMAKE_COMMAND@" -E copy "@EDITOR_MODULE@" "@module@" VERBATIM)
add_custom_target(BrokenGame
    COMMAND "@CMAKE_COMMAND@" -E echo "Fixture compiler failure"
    COMMAND "@CMAKE_COMMAND@" -E false VERBATIM)
]=] @ONLY)
set(platform_args)
if (NOT TEST_PLATFORM STREQUAL "")
    list(APPEND platform_args -A "${TEST_PLATFORM}")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -G "${TEST_GENERATOR}" ${platform_args} -S "${root}" -B "${root}/build"
    RESULT_VARIABLE configured OUTPUT_VARIABLE configure_output ERROR_VARIABLE configure_errors)
if (NOT configured STREQUAL "0")
    message(FATAL_ERROR "Standalone fixture configure failed: ${configure_output}\n${configure_errors}")
endif()

set(requested_renderer "${API}")
function(check_launch id expected_exit)
    file(REMOVE "${record}" "${working_dir}/launch-record.tmp")
    execute_process(
        COMMAND "${EDITOR}" "--project=${project}" "--renderer=${requested_renderer}" "--launch-play=${id}"
            "--state-directory=${root}/profile" ${ARGN}
        TIMEOUT "${launch_timeout}"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${TEST_ROOT}/${id}-stdout.log" "${output}")
    file(WRITE "${TEST_ROOT}/${id}-stderr.log" "${errors}")
    if (NOT result STREQUAL expected_exit)
        message(FATAL_ERROR "Qt play '${id}' exited ${result}, expected ${expected_exit}.\n${errors}")
    endif()
    if (expected_exit STREQUAL "0")
        foreach(attempt RANGE 1 30)
            if (EXISTS "${record}")
                break()
            endif()
            execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
        endforeach()
        if (NOT EXISTS "${record}" OR NOT output MATCHES "Launched standalone: Run Game")
            message(FATAL_ERROR "Qt did not start '${id}' with the correct executable, directory, and arguments")
        endif()
        file(STRINGS "${record}" launched)
        if (NOT launched STREQUAL "${API};child value;inherited")
            message(FATAL_ERROR "Incorrect standalone runtime environment: ${launched}")
        endif()
    elseif (EXISTS "${record}" OR output MATCHES "Launched standalone:")
        message(FATAL_ERROR "Qt started a runtime for the failed '${id}' launch")
    endif()
    if (id STREQUAL "build")
        if (NOT EXISTS "${built_executable}" OR NOT output MATCHES "restored scene=fixture/scene.*Launched standalone:")
            message(FATAL_ERROR "Qt did not finish reload and the standalone build before playback")
        endif()
    elseif (id STREQUAL "build-failed")
        if (NOT errors MATCHES "Standalone build failed with exit code")
            message(FATAL_ERROR "Qt did not report the standalone compiler failure")
        endif()
    elseif (id STREQUAL "unknown" AND NOT errors MATCHES "Unknown play configuration: unknown")
        message(FATAL_ERROR "Qt did not report the missing play configuration")
    endif()
    if (EXISTS "${root}/profile")
        message(FATAL_ERROR "Bounded standalone launch wrote to its workspace profile")
    endif()
endfunction()

check_launch(direct "0" --exit-after-play-launch)
check_launch(build "0" --rebuild-gameplay --frames=4)
check_launch(build-failed "1" --exit-after-play-launch)
check_launch(unknown "1" --exit-after-play-launch)

if (API STREQUAL "d3d12")
    string(JSON descriptor SET "${descriptor}" rendering [=[{"windows":["vulkan","d3d12"]}]=])
    file(WRITE "${project}" "${descriptor}")
    set(ENV{PHLOSION_VULKAN_SHADER_DIR} "${TEST_ROOT}/unavailable-vulkan-shaders")
    set(requested_renderer auto)
    check_launch(direct "0" --exit-after-play-launch)
    file(READ "${TEST_ROOT}/direct-stderr.log" fallback_errors)
    if (NOT fallback_errors MATCHES "vulkan initialization failed")
        message(FATAL_ERROR "Auto did not attempt the first enrolled renderer before falling back")
    endif()
    file(RENAME "${TEST_ROOT}/direct-stdout.log" "${TEST_ROOT}/auto-fallback-stdout.log")
    file(RENAME "${TEST_ROOT}/direct-stderr.log" "${TEST_ROOT}/auto-fallback-stderr.log")
    set(requested_renderer vulkan)
    check_launch(direct "1" --exit-after-play-launch)
    file(READ "${TEST_ROOT}/direct-stderr.log" explicit_errors)
    if (NOT explicit_errors MATCHES "vulkan initialization failed")
        message(FATAL_ERROR "The explicit renderer failure was lost")
    endif()
endif()
