cmake_minimum_required(VERSION 3.22)

file(READ "${PROJECT}" descriptor)
string(JSON descriptor SET "${descriptor}" editor_plugin directory [["modules"]])
string(JSON descriptor SET "${descriptor}" gameplay_reload [=[
    {"build_directory":"build","target":"GameModule","watch":["src"],"debounce_ms":250}
]=])
set(ENV{QT_SCALE_FACTOR} "1")

function(check_reload mode replacement expected_exit expected_message)
    set(root "${TEST_ROOT}/${mode}")
    file(MAKE_DIRECTORY "${root}/modules" "${root}/src")
    set(project "${root}/phlosion.project.json")
    set(module "${root}/modules/PublicAssetFixtureEditorPlugin.dll")
    set(handshake "${root}/scene.json")
    file(REMOVE "${handshake}")
    file(WRITE "${project}" "${descriptor}")
    file(WRITE "${root}/src/game.cpp" "// Watched fixture source\n")
    file(COPY_FILE "${WORKING_MODULE}" "${module}")
    file(CONFIGURE OUTPUT "${root}/CMakeLists.txt" CONTENT [=[
cmake_minimum_required(VERSION 3.22)
project(GameplayFixture NONE)
add_custom_target(GameModule
    COMMAND "@CMAKE_COMMAND@" -E copy_if_different "@replacement@" "@module@"
    VERBATIM)
]=] @ONLY)
    set(platform_args)
    if (NOT TEST_PLATFORM STREQUAL "")
        list(APPEND platform_args -A "${TEST_PLATFORM}")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -G "${TEST_GENERATOR}" ${platform_args} -S "${root}" -B "${root}/build"
        RESULT_VARIABLE configured OUTPUT_VARIABLE configure_output ERROR_VARIABLE configure_errors)
    if (NOT configured STREQUAL "0")
        message(FATAL_ERROR "Fixture configure failed: ${configure_output}\n${configure_errors}")
    endif()
    set(ENV{PHLOSION_FIXTURE_HANDSHAKE} "${handshake}")
    execute_process(
        COMMAND "${EDITOR}" "--project=${project}" "--renderer=${API}" --rebuild-gameplay --frames=6
            --open-scene-at=2:fixture/alternate "--state-directory=${root}/profile" ${ARGN}
        TIMEOUT 55
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/stdout.log" "${output}")
    file(WRITE "${root}/stderr.log" "${errors}")
    if (NOT result STREQUAL expected_exit OR NOT output MATCHES "${expected_message}")
        message(FATAL_ERROR "${mode} reload returned ${result}. See ${root}/stdout.log\n${errors}")
    endif()
    if (mode STREQUAL "rollback" AND NOT errors MATCHES "replacement fixture failed renderer prewarm")
        message(FATAL_ERROR "The replacement did not reach renderer prewarm. See ${root}/stderr.log")
    endif()
    if (EXISTS "${root}/profile")
        message(FATAL_ERROR "The bounded reload wrote to its workspace profile")
    endif()
    file(SHA256 "${module}" built_version)
    file(SHA256 "${replacement}" expected_version)
    if (NOT built_version STREQUAL expected_version)
        message(FATAL_ERROR "The build target did not replace the normal DLL output")
    endif()
    file(READ "${handshake}" scene)
    string(JSON active GET "${scene}" active root)
    if (NOT active STREQUAL "fixture/scene-b")
        message(FATAL_ERROR "The reopened workspace lost the active scene")
    endif()
    file(GLOB live_copies "${root}/modules/.live-*.dll")
    if (live_copies)
        message(FATAL_ERROR "Gameplay DLL copies survived process shutdown: ${live_copies}")
    endif()
endfunction()

file(MAKE_DIRECTORY "${TEST_ROOT}")
set(valid_replacement "${TEST_ROOT}/rebuilt-gameplay.dll")
file(COPY_FILE "${WORKING_MODULE}" "${valid_replacement}")
# Distinct output bytes keep the copy operation observable without changing its ABI.
file(APPEND "${valid_replacement}" "Qt gameplay reload fixture")
check_reload(success "${valid_replacement}" "0" "restored scene=fixture/alternate")
check_reload(hidden "${valid_replacement}" "0" "restored scene=fixture/alternate" --hidden --viewport-size=640x360)
check_reload(rollback "${REJECTED_MODULE}" "1" "restored previous module scene=fixture/alternate")
