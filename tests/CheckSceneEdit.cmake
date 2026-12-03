cmake_minimum_required(VERSION 3.22)

string(RANDOM LENGTH 12 suffix)
set(root "${TEST_ROOT}/scene edit ${suffix}")
set(project "${root}/phlosion.project.json")
set(scene "${root}/scenes/fixture.scene.json")
file(MAKE_DIRECTORY "${root}" "${root}/cwd")
file(COPY_FILE "${PROJECT}" "${project}")
file(COPY "${MODULE}" DESTINATION "${root}")

function(run_tool case error_pattern)
    execute_process(COMMAND "${TOOL}" "--project=${project}" ${ARGN}
        WORKING_DIRECTORY "${root}/cwd" TIMEOUT 12
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/${case}.log" "${output}\n${errors}")
    if (error_pattern STREQUAL "")
        if (NOT result STREQUAL "0" OR NOT output MATCHES "\\[PhlosionSceneEdit\\] ([^\r\n]+)")
            message(FATAL_ERROR "${case} did not report scene edits (${result}). See ${root}/${case}.log")
        endif()
        set(report "${CMAKE_MATCH_1}" PARENT_SCOPE)
    elseif (NOT result STREQUAL "1" OR NOT errors MATCHES "${error_pattern}" OR
            output MATCHES "\\[PhlosionSceneEdit\\]")
        message(FATAL_ERROR "${case} was not rejected (${result}). See ${root}/${case}.log")
    endif()
endfunction()

function(check_marker report field index expected)
    string(JSON value GET "${report}" "${field}" "${index}" translation 0)
    string(JSON id GET "${report}" "${field}" "${index}" id)
    if (NOT id STREQUAL "marker" OR NOT value EQUAL expected)
        message(FATAL_ERROR "Unexpected marker pose in ${field}. See ${root}")
    endif()
endfunction()

function(check_inventory expected)
    string(JSON version GET "${report}" schema)
    string(JSON project_id GET "${report}" project_id)
    string(JSON scene_id GET "${report}" scene_id)
    if (NOT version STREQUAL "phlosion-scene-edit-report-v1" OR
        NOT project_id STREQUAL "phlosion-public-asset-fixture" OR NOT scene_id STREQUAL "fixture/scene")
        message(FATAL_ERROR "The scene edit report did not identify the open project. See ${root}")
    endif()
    string(JSON count LENGTH "${report}" layout_objects)
    foreach(index RANGE 0 "${count}")
        string(JSON id ERROR_VARIABLE error GET "${report}" layout_objects "${index}" id)
        if (id STREQUAL "marker")
            check_marker("${report}" layout_objects "${index}" "${expected}")
            return()
        endif()
    endforeach()
    message(FATAL_ERROR "The scene edit inventory is missing the marker. See ${root}")
endfunction()

run_tool(inventory "" --assets --project-commands)
check_inventory(0)
string(JSON command_count LENGTH "${report}" project_commands)
string(JSON command_id GET "${report}" project_commands 0 id)
string(JSON command_fields LENGTH "${report}" project_commands 0 fields)
string(JSON command_confirmation GET "${report}" project_commands 0 confirmation_required)
if (NOT command_count EQUAL 1 OR NOT command_id STREQUAL "fixture-status" OR
    NOT command_fields EQUAL 0 OR command_confirmation)
    message(FATAL_ERROR "The terminal scene editor did not report the fixture's project command. See ${root}")
endif()
string(JSON size LENGTH "${report}" assets)
if (size LESS 1)
    message(FATAL_ERROR "The terminal scene editor did not expose its project asset catalog. See ${root}")
endif()
math(EXPR last_asset "${size} - 1")
foreach(index RANGE 0 "${last_asset}")
    string(JSON id GET "${report}" assets "${index}" id)
    if (id MATCHES "^fixture/mesh/marker-")
        set(marker_asset_id "${id}")
        string(JSON marker_previewable GET "${report}" assets "${index}" previewable)
        string(JSON marker_instantiable GET "${report}" assets "${index}" scene_instantiable)
        break()
    endif()
endforeach()
if (NOT marker_previewable OR NOT marker_instantiable)
    message(FATAL_ERROR "The asset catalog did not report the marker's capabilities. See ${root}")
endif()
run_tool(asset "" "--asset=${marker_asset_id}")
string(JSON asset_id GET "${report}" asset id)
string(JSON runtime_asset GET "${report}" asset project_runtime)
if (NOT asset_id STREQUAL marker_asset_id OR NOT runtime_asset)
    message(FATAL_ERROR "The tool did not inspect the requested project asset. See ${root}")
endif()
run_tool(missing_asset "No asset with ID or path" --asset=fixture/missing)

execute_process(COMMAND "${COOKER}" "${project}" "${root}/content"
    WORKING_DIRECTORY "${root}/cwd" TIMEOUT 15
    RESULT_VARIABLE cooked OUTPUT_VARIABLE cook_output ERROR_VARIABLE cook_errors)
file(WRITE "${root}/cook.log" "${cook_output}\n${cook_errors}")
if (NOT cooked STREQUAL "0")
    message(FATAL_ERROR "Cooked scene inspection fixture failed (${cooked}). See ${root}/cook.log")
endif()
run_tool(cooked_scene "" --asset=content/fixture/scene-a.phscene)
string(JSON archive_kind GET "${report}" asset cooked_archive kind)
string(JSON archive_id GET "${report}" asset cooked_archive id)
string(JSON file_count LENGTH "${report}" asset cooked_archive files)
string(JSON dependency_count LENGTH "${report}" asset cooked_archive declared_dependencies)
string(JSON first_file_hash GET "${report}" asset cooked_archive files 0 content_hash)
if (NOT archive_kind STREQUAL "scene" OR NOT archive_id STREQUAL "fixture/scene" OR
    file_count LESS 1 OR dependency_count LESS 1 OR NOT first_file_hash MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "The scene archive report omitted validated contents. See ${root}/cooked_scene.log")
endif()
get_filename_component(module_name "${MODULE}" NAME)
file(RENAME "${root}/${module_name}" "${root}/unused-${module_name}")
run_tool(cooked_batch "" --cooked-asset=content/fixture/scene-a.phscene --cooked-asset=content/fixture/scene-a.phscene)
string(JSON batch_schema GET "${report}" schema)
string(JSON batch_count LENGTH "${report}" assets)
string(JSON batch_archive GET "${report}" assets 1 cooked_archive id)
if (NOT batch_schema STREQUAL "phlosion-cooked-asset-report-v1" OR NOT batch_count EQUAL 2 OR
    NOT batch_archive STREQUAL archive_id OR EXISTS "${scene}")
    message(FATAL_ERROR "Cooked inspection should resolve mounted files without loading the editor module.")
endif()
run_tool(cooked_unmounted "No asset with ID or path" "--cooked-asset=${root}/other.phlo")
run_tool(cooked_combined "cannot be combined" --cooked-asset=content/fixture/scene-a.phscene --scene=fixture/scene)
file(RENAME "${root}/unused-${module_name}" "${root}/${module_name}")

file(WRITE "${root}/preview.json" [=[
{"schema":"phlosion-scene-transform-script-v1","steps":[
    {"frame":12,"op":"preview","object":"marker","translation":[0.5,0.25,0]},
    {"frame":35,"op":"inspect","object":"marker"}
]}
]=])
run_tool(preview "" "--script=${root}/preview.json")
check_marker("${report}" scene_transform_inspections 0 0.5)
check_inventory(0)
if (EXISTS "${scene}")
    message(FATAL_ERROR "Inspecting the preview saved a scene. See ${root}")
endif()

file(WRITE "${root}/save.json" [=[
{"schema":"phlosion-scene-transform-script-v1","project_id":"phlosion-public-asset-fixture","scene_id":"fixture/scene","steps":[
    {"frame":0,"op":"expect","object":"marker","translation":[0,0,0]},
    {"frame":1,"op":"apply","object":"marker","translation":[0.5,0.25,0]},
    {"frame":2,"op":"undo"},
    {"frame":3,"op":"inspect","object":"marker"},
    {"frame":4,"op":"redo"},
    {"frame":5,"op":"inspect","object":"marker"}
]}
]=])
run_tool(no_write "requires --write" "--script=${root}/save.json")
run_tool(wrong_scene "expects scene fixture/scene" --scene=fixture/alternate "--script=${root}/save.json" --write)
run_tool(asset_preflight "No asset with ID or path" --asset=fixture/missing "--script=${root}/save.json" --write)
file(WRITE "${root}/content/corrupt.phscene" "Bad scene archive")
run_tool(corrupt_scene "PHRC" --asset=content/corrupt.phscene "--script=${root}/save.json" --write)
if (EXISTS "${scene}" OR EXISTS "${root}/scenes/fixture-alt.scene.json")
    message(FATAL_ERROR "Rejected commands saved a scene. See ${root}")
endif()

run_tool(save "" "--script=${root}/save.json" --write)
check_marker("${report}" scene_transform_inspections 0 0)
check_marker("${report}" scene_transform_inspections 1 0.5)
check_inventory(0.5)
file(SHA256 "${scene}" saved)
run_tool(stale "The scene transform changed for marker" "--script=${root}/save.json" --write)
file(SHA256 "${scene}" after)
if (NOT after STREQUAL saved)
    message(FATAL_ERROR "The stale script changed saved scene bytes. See ${root}")
endif()
run_tool(reopen "")
check_inventory(0.5)
