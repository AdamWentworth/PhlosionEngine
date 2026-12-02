cmake_minimum_required(VERSION 3.22)

file(MAKE_DIRECTORY "${TEST_ROOT}")
file(READ "${PROJECT}" descriptor)
string(JSON descriptor SET "${descriptor}" editor_packages
    [=[[{"id":"fixture.legacy-tools","version":"0.1.0","library":"FixtureLegacyTools","directory":"packages"}]]=])
set(project "${TEST_ROOT}/Legacy package project.json")
set(profile "${TEST_ROOT}/profile")
file(WRITE "${project}" "${descriptor}")
execute_process(COMMAND "${EDITOR}" "--project=${project}" --hidden --frames=1 "--state-directory=${profile}"
    TIMEOUT 20 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
if (NOT result STREQUAL "1" OR NOT errors MATCHES "legacy editor to load its Dear ImGui packages" OR
    NOT errors MATCHES "fixture\\.legacy-tools 0\\.1\\.0" OR EXISTS "${profile}" OR output MATCHES "\\[Qt Scene\\]")
    message(FATAL_ERROR "Qt did not report the required legacy package before rendering (${result}).\n${output}\n${errors}")
endif()
