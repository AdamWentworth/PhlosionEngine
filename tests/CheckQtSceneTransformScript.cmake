cmake_minimum_required(VERSION 3.22)

set(editor_timeout 30)
set(runtime_timeout 20)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    set(editor_timeout 60)
    set(runtime_timeout 75)
endif()

string(RANDOM LENGTH 12 suffix)
set(root "${TEST_ROOT}/scene editing ${suffix}")
set(project "${root}/phlosion.project.json")
set(scene "${root}/scenes/fixture.scene.json")
file(MAKE_DIRECTORY "${root}/scenes")
file(COPY_FILE "${PROJECT}" "${project}")
file(COPY "${MODULE}" DESTINATION "${root}")

function(run_editor case frame_count script)
    set(metrics "${root}/${case}.json")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${root}/${case}.png")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "2")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_DEFER} "0")
    file(WRITE "${root}/steps.json" "${script}")
    execute_process(COMMAND "${EDITOR}" "--project=${project}" "--renderer=${API}"
        --hidden --viewport-size=640x360 "--frames=${frame_count}"
        "--state-directory=${root}/profile" "--metrics-output=${metrics}"
        "--scene-transform-script=${root}/steps.json"
        TIMEOUT ${editor_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/${case}.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT EXISTS "${metrics}" OR NOT EXISTS "${root}/${case}.png" OR
        NOT output MATCHES "size=640x360 frame=2")
        message(FATAL_ERROR "${case} failed (${result}). See ${root}/${case}.log")
    endif()
    file(READ "${metrics}" data)
    string(JSON inspections GET "${data}" capture scene_transform_inspections)
    set(inspections "${inspections}" PARENT_SCOPE)
endfunction()

function(check_pose index frame x yaw scale disabled)
    string(JSON actual_id GET "${inspections}" ${index} id)
    string(JSON actual_frame GET "${inspections}" ${index} frame)
    string(JSON actual_x GET "${inspections}" ${index} translation 0)
    string(JSON actual_yaw GET "${inspections}" ${index} rotation_degrees 1)
    string(JSON actual_scale GET "${inspections}" ${index} scale 2)
    string(JSON actual_disabled GET "${inspections}" ${index} suppressed)
    if (NOT actual_id STREQUAL "marker" OR NOT actual_frame EQUAL frame OR NOT actual_x EQUAL x OR
        NOT actual_yaw EQUAL yaw OR NOT actual_scale EQUAL scale OR NOT actual_disabled STREQUAL disabled)
        message(FATAL_ERROR "Unexpected marker state at frame ${frame}. See ${root}")
    endif()
endfunction()

function(cook_and_capture case)
    set(cooked "${root}/cooked-${case}")
    execute_process(COMMAND "${COOKER}" "${project}" "${cooked}" --scene=fixture/scene
        TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    if (NOT result STREQUAL "0")
        message(FATAL_ERROR "${case} scene cook failed (${result}).\n${output}\n${errors}")
    endif()
    set(report "${root}/runtime-${case}.json")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "${root}/runtime-${case}.png")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_FRAME} "2")
    set(ENV{PHLOSION_BACKEND_SCREENSHOT_DEFER} "0")
    execute_process(COMMAND "${RUNTIME}" "--api=${API}" "--cooked-root=${cooked}"
        "--handshake=${report}" --logical-frame=0 --screenshot-frame=2
        TIMEOUT ${runtime_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/runtime-${case}.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT EXISTS "${report}" OR NOT EXISTS "${root}/runtime-${case}.png")
        message(FATAL_ERROR "The standalone runtime did not render ${case} (${result}). See ${root}/runtime-${case}.log")
    endif()
    file(READ "${report}" data)
    string(JSON backend GET "${data}" actual_backend)
    string(JSON host GET "${data}" host)
    if (NOT backend STREQUAL API OR NOT host STREQUAL "runtime")
        message(FATAL_ERROR "The cooked fixture used an unexpected backend or host. See ${report}")
    endif()
    set("runtime_${case}" "${data}" PARENT_SCOPE)
endfunction()

cook_and_capture(source)
run_editor(draft 4 [=[
{"schema":"phlosion-scene-transform-script-v1","steps":[
    {"frame":0,"op":"preview","object":"marker","translation":[0.5,0.25,0]},
    {"frame":1,"op":"inspect","object":"marker"}
]}
]=])
check_pose(0 1 0.5 0 1 OFF)
if (EXISTS "${scene}")
    message(FATAL_ERROR "Preview created an authored scene. See ${root}")
endif()

run_editor(history 15 [=[
{"schema":"phlosion-scene-transform-script-v1",
 "project_id":"phlosion-public-asset-fixture","scene_id":"fixture/scene","steps":[
    {"frame":0,"op":"inspect","object":"marker"},
    {"frame":1,"op":"preview","object":"marker","translation":[0.5,0.25,0]},
    {"frame":2,"op":"preview","object":"marker","rotation_degrees":[0,45,0],"scale":[1,1,1.5]},
    {"frame":3,"op":"inspect","object":"marker"},
    {"frame":4,"op":"cancel"},
    {"frame":5,"op":"inspect","object":"marker"},
    {"frame":6,"op":"preview","object":"marker","translation":[0.5,0.25,0],"rotation_degrees":[0,45,0],"scale":[1,1,1.5]},
    {"frame":7,"op":"commit"},
    {"frame":8,"op":"undo"},
    {"frame":9,"op":"inspect","object":"marker"},
    {"frame":10,"op":"redo"},
    {"frame":11,"op":"inspect","object":"marker"},
    {"frame":12,"op":"apply","object":"marker","suppressed":true},
    {"frame":13,"op":"inspect","object":"marker"},
    {"frame":14,"op":"expect","object":"marker","scale":[1,1,1.5],"suppressed":true}
]}
]=])
check_pose(0 0 0 0 1 OFF)
check_pose(1 3 0.5 45 1.5 OFF)
check_pose(2 5 0 0 1 OFF)
check_pose(3 9 0 0 1 OFF)
check_pose(4 11 0.5 45 1.5 OFF)
check_pose(5 13 0.5 45 1.5 ON)

run_editor(reopen 3 [=[
{"schema":"phlosion-scene-transform-script-v1","steps":[
    {"frame":0,"op":"inspect","object":"marker"}
]}
]=])
check_pose(0 0 0.5 45 1.5 ON)
if (NOT EXISTS "${scene}" OR EXISTS "${root}/profile")
    message(FATAL_ERROR "Unexpected authored file or workspace profile state. See ${root}")
endif()

file(SHA256 "${scene}" before)
cook_and_capture(edited)
string(JSON source_marker TYPE "${runtime_source}" objects marker)
string(JSON edited_marker ERROR_VARIABLE marker_error TYPE "${runtime_edited}" objects marker)
string(JSON source_triangles GET "${runtime_source}" active triangles)
string(JSON edited_triangles GET "${runtime_edited}" active triangles)
if (NOT source_marker STREQUAL "OBJECT" OR NOT marker_error MATCHES "not found" OR
    NOT edited_triangles LESS source_triangles)
    message(FATAL_ERROR "The cooked edit did not hide its saved marker in the standalone runtime. See ${root}")
endif()

function(reject_editor case error_pattern script)
    file(WRITE "${root}/${case}-steps.json" "${script}")
    execute_process(COMMAND "${EDITOR}" "--project=${project}" "--renderer=${API}" --hidden --frames=3
        "--state-directory=${root}/profile" "--scene-transform-script=${root}/${case}-steps.json"
        TIMEOUT ${editor_timeout} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/${case}.log" "${output}\n${errors}")
    file(SHA256 "${scene}" after)
    if (NOT result STREQUAL "1" OR NOT errors MATCHES "${error_pattern}" OR NOT after STREQUAL before)
        message(FATAL_ERROR "${case} failed (${result}) or changed the scene. See ${root}/${case}.log")
    endif()
endfunction()

set(ENV{PHLOSION_BACKEND_SCREENSHOT_PATH} "")
reject_editor(invalid "Scene transform frames must increase" [=[
{"schema":"phlosion-scene-transform-script-v1","steps":[
    {"frame":0,"op":"apply","object":"marker","translation":[0,0,0]},
    {"frame":0,"op":"inspect","object":"marker"}
]}
]=])
reject_editor(wrong_scene "expects scene fixture/alternate" [=[
{"schema":"phlosion-scene-transform-script-v1","scene_id":"fixture/alternate","steps":[
    {"frame":0,"op":"apply","object":"marker","translation":[0,0,0]}
]}
]=])
reject_editor(stale "The scene transform changed for marker" [=[
{"schema":"phlosion-scene-transform-script-v1","scene_id":"fixture/scene","steps":[
    {"frame":0,"op":"expect","object":"marker","translation":[0,0,0]},
    {"frame":1,"op":"apply","object":"marker","suppressed":false}
]}
]=])
