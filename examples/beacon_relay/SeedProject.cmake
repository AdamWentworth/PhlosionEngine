set(DESTINATION "${PROJECT_DIR}/scenes/relay.scene.json")
if(NOT EXISTS "${DESTINATION}")
    get_filename_component(directory "${DESTINATION}" DIRECTORY)
    file(MAKE_DIRECTORY "${directory}")
    file(COPY_FILE "${SEED}" "${DESTINATION}" ONLY_IF_DIFFERENT)
endif()

if(NOT EXISTS "${PROJECT_DIR}/content/beacon.phlo")
    execute_process(COMMAND "${COOKER}" import "${SOURCE}" "${PROJECT_DIR}/content/beacon.phlo"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
