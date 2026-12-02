cmake_minimum_required(VERSION 3.22)

string(RANDOM LENGTH 12 suffix)
set(root "${TEST_ROOT}/scene batch ${suffix}")
set(project "${root}/phlosion.project.json")
set(scene "${root}/scenes/fixture.scene.json")
file(MAKE_DIRECTORY "${root}/scenes")
file(COPY_FILE "${PROJECT}" "${project}")
file(COPY "${MODULE}" DESTINATION "${root}")
execute_process(COMMAND "${SEEDER}" "${MODULE}" "${root}/seed"
    TIMEOUT 15 RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
file(GLOB seeded "${root}/seed/scene edit */fixture.scene.json")
list(LENGTH seeded seed_count)
if (NOT result STREQUAL "0" OR NOT seed_count EQUAL 1)
    message(FATAL_ERROR "Could not prepare the scene batch fixture (${result}).\n${output}\n${errors}")
endif()
file(COPY_FILE "${seeded}" "${scene}")
file(READ "${scene}" initial)
string(JSON node_count LENGTH "${initial}" nodes)
math(EXPR last_node "${node_count} - 1")
foreach(index RANGE 0 "${last_node}")
    string(JSON kind ERROR_VARIABLE ignored TYPE "${initial}" nodes "${index}" components prefab_instance)
    if (kind STREQUAL "OBJECT")
        string(JSON copied GET "${initial}" nodes "${index}" id)
        set(copy_index "${index}")
        break()
    endif()
endforeach()
if (NOT copied)
    message(FATAL_ERROR "The seeded scene has no second editable marker. See ${scene}")
endif()

set(script "${root}/steps.json")
string(JSON copied_translation GET "${initial}" nodes "${copy_index}" components transform translation)
file(WRITE "${script}" "{
  \"schema\": \"phlosion-scene-transform-script-v1\",
  \"project_id\": \"phlosion-public-asset-fixture\",
  \"scene_id\": \"fixture/scene\",
  \"steps\": [
    {\"frame\":0,\"op\":\"inspect\",\"object\":\"marker\"},
    {\"frame\":1,\"op\":\"inspect\",\"object\":\"${copied}\"},
    {\"frame\":2,\"op\":\"apply_batch\",\"edits\":[
      {\"object\":\"marker\",\"translation\":[1.5,0.25,0]},
      {\"object\":\"${copied}\",\"expect\":{\"translation\":${copied_translation}},\"translation\":[2.25,0.25,0]}
    ]},
    {\"frame\":3,\"op\":\"inspect\",\"object\":\"marker\"},
    {\"frame\":4,\"op\":\"inspect\",\"object\":\"${copied}\"},
    {\"frame\":5,\"op\":\"undo\"},
    {\"frame\":6,\"op\":\"inspect\",\"object\":\"marker\"},
    {\"frame\":7,\"op\":\"inspect\",\"object\":\"${copied}\"},
    {\"frame\":8,\"op\":\"redo\"},
    {\"frame\":9,\"op\":\"inspect\",\"object\":\"marker\"},
    {\"frame\":10,\"op\":\"inspect\",\"object\":\"${copied}\"}
  ]
}")

if (EDITOR)
    set(metrics "${root}/metrics.json")
    execute_process(COMMAND "${EDITOR}" "--project=${project}" "--renderer=${API}" --hidden
        --frames=11 --viewport-size=640x360 "--scene-transform-script=${script}" "--metrics-output=${metrics}"
        WORKING_DIRECTORY "${root}" TIMEOUT 45
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/editor.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT EXISTS "${metrics}")
        message(FATAL_ERROR "Qt scene batch failed (${result}). See ${root}/editor.log")
    endif()
    file(READ "${metrics}" data)
    string(JSON inspections GET "${data}" capture scene_transform_inspections)
else()
    execute_process(COMMAND "${TOOL}" "--project=${project}" "--script=${script}" --write
        WORKING_DIRECTORY "${root}" TIMEOUT 15
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/tool.log" "${output}\n${errors}")
    if (NOT result STREQUAL "0" OR NOT output MATCHES "\\[PhlosionSceneEdit\\] ([^\r\n]+)")
        message(FATAL_ERROR "Terminal scene batch failed (${result}). See ${root}/tool.log")
    endif()
    string(JSON inspections GET "${CMAKE_MATCH_1}" scene_transform_inspections)
endif()

function(check_group first marker_x copied_x)
    set(ids marker "${copied}")
    set(positions "${marker_x}" "${copied_x}")
    foreach(offset RANGE 0 1)
        math(EXPR index "${first} + ${offset}")
        list(GET ids "${offset}" expected_id)
        list(GET positions "${offset}" expected_x)
        string(JSON id GET "${inspections}" "${index}" id)
        string(JSON x GET "${inspections}" "${index}" translation 0)
        if (NOT id STREQUAL expected_id OR NOT x EQUAL expected_x)
            message(FATAL_ERROR "Unexpected scene batch state at inspection ${index}. See ${root}")
        endif()
    endforeach()
endfunction()

string(JSON marker_start GET "${inspections}" 0 translation 0)
string(JSON copied_start GET "${inspections}" 1 translation 0)
check_group(2 1.5 2.25)
check_group(4 "${marker_start}" "${copied_start}")
check_group(6 1.5 2.25)
file(READ "${scene}" saved)
string(JSON marker_saved GET "${saved}" nodes 0 components transform translation 0)
string(JSON copied_saved GET "${saved}" nodes "${copy_index}" components transform translation 0)
if (NOT marker_saved EQUAL 1.5 OR NOT copied_saved EQUAL 2.25)
    message(FATAL_ERROR "The scene batch was not saved to disk. See ${scene}")
endif()

if (TOOL AND NOT EDITOR)
    file(WRITE "${script}" "{
      \"schema\":\"phlosion-scene-transform-script-v1\",
      \"project_id\":\"phlosion-public-asset-fixture\",\"scene_id\":\"fixture/scene\",
      \"steps\":[{\"frame\":0,\"op\":\"apply_batch\",\"edits\":[
        {\"object\":\"marker\",\"translation\":[3.0,0.25,0]},
        {\"object\":\"${copied}\",\"expect\":{\"translation\":[999,0.25,0]},\"suppressed\":true}
      ]}]
    }")
    execute_process(COMMAND "${TOOL}" "--project=${project}" "--script=${script}" --write
        WORKING_DIRECTORY "${root}" TIMEOUT 15
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors)
    file(WRITE "${root}/stale-guard.log" "${output}\n${errors}")
    file(READ "${scene}" after_rejected)
    if (NOT result STREQUAL "1" OR NOT errors MATCHES "scene transform changed for ${copied}"
        OR NOT after_rejected STREQUAL saved)
        message(FATAL_ERROR "A stale batch guard did not preserve the scene. See ${root}/stale-guard.log")
    endif()
endif()
