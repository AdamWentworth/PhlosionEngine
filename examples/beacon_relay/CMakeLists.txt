add_library(beacon_relay_scene STATIC Relay.cpp)
target_link_libraries(beacon_relay_scene PUBLIC Phlosion::Core glm::glm)
phlosion_apply_settings(beacon_relay_scene)

add_executable(BeaconRelay Runtime.cpp)
target_compile_definitions(BeaconRelay PRIVATE SDL_MAIN_HANDLED)
target_link_libraries(BeaconRelay PRIVATE beacon_relay_scene engine_render engine_platform engine_sdl_replay
    nlohmann_json::nlohmann_json SDL2::SDL2)
phlosion_apply_settings(BeaconRelay)

add_executable(BeaconRelayCook Cook.cpp)
target_link_libraries(BeaconRelayCook PRIVATE beacon_relay_scene engine_editor_core engine_render nlohmann_json::nlohmann_json)
phlosion_apply_settings(BeaconRelayCook)

add_library(BeaconRelayEditor MODULE Editor.cpp)
target_compile_definitions(BeaconRelayEditor PRIVATE PHLOSION_EDITOR_BUILD_CONFIGURATION="$<CONFIG>")
target_link_libraries(BeaconRelayEditor PRIVATE beacon_relay_scene engine_editor_core engine_platform)
phlosion_apply_settings(BeaconRelayEditor)

set(relay_directory "${CMAKE_BINARY_DIR}/beacon-relay/$<CONFIG>")
set_target_properties(BeaconRelay BeaconRelayCook BeaconRelayEditor PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${relay_directory}" LIBRARY_OUTPUT_DIRECTORY "${relay_directory}")
file(GENERATE OUTPUT "${relay_directory}/phlosion.project.json" INPUT phlosion.project.json.in)
set(relay_layout "${CMAKE_CURRENT_SOURCE_DIR}/scenes/relay.scene.json")
set(relay_source "${CMAKE_CURRENT_SOURCE_DIR}/source/beacon.gltf")
add_custom_target(BeaconRelayProject
    COMMAND "${CMAKE_COMMAND}" "-DSEED=${relay_layout}" "-DPROJECT_DIR=${relay_directory}"
        "-DSOURCE=${relay_source}" "-DCOOKER=$<TARGET_FILE:BeaconRelayCook>" -P "${CMAKE_CURRENT_SOURCE_DIR}/SeedProject.cmake"
    COMMAND "$<TARGET_FILE:BeaconRelayCook>" "${relay_directory}/phlosion.project.json" "${relay_directory}/content"
    DEPENDS BeaconRelay BeaconRelayCook BeaconRelayEditor
    VERBATIM)

if(WIN32)
    add_dependencies(BeaconRelay PhlosionShaderCompilerRuntime)
    add_custom_command(TARGET BeaconRelay POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_phlosion_dxc_dir}/dxcompiler.dll"
            "${_phlosion_dxc_dir}/dxil.dll" "$<TARGET_FILE_DIR:BeaconRelay>" VERBATIM)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT BeaconRelayRuntime)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ".")
    include(InstallRequiredSystemLibraries)
    install(TARGETS BeaconRelay RUNTIME_DEPENDENCY_SET BeaconRelayDependencies RUNTIME DESTINATION "." COMPONENT BeaconRelayRuntime)
    install(RUNTIME_DEPENDENCY_SET BeaconRelayDependencies
        PRE_EXCLUDE_REGEXES "^(api-ms-|ext-ms-)"
        POST_EXCLUDE_REGEXES "[/\\\\]([Ss]ystem32|[Ss]ys[Ww][Oo][Ww]64)[/\\\\]"
        RUNTIME DESTINATION "." COMPONENT BeaconRelayRuntime)
    install(FILES "${_phlosion_dxc_dir}/dxcompiler.dll" "${_phlosion_dxc_dir}/dxil.dll"
        DESTINATION "." COMPONENT BeaconRelayRuntime)
else()
    install(TARGETS BeaconRelay RUNTIME DESTINATION "." COMPONENT BeaconRelayRuntime)
endif()
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/NOTICE.md" "${CMAKE_CURRENT_SOURCE_DIR}/PLAY.txt"
    DESTINATION "." COMPONENT BeaconRelayRuntime)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/licenses/" DESTINATION licenses COMPONENT BeaconRelayRuntime)
if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
    foreach(dependency IN ITEMS glm sdl2 vulkan-loader stb)
        set(notice "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/${dependency}/copyright")
        if(EXISTS "${notice}")
            install(FILES "${notice}" DESTINATION licenses RENAME "${dependency}.txt" COMPONENT BeaconRelayRuntime)
        endif()
    endforeach()
endif()
install(FILES ${PHLOSION_VULKAN_SHADER_OUTPUTS} DESTINATION "shaders/vulkan" COMPONENT BeaconRelayRuntime)
install(FILES "${relay_directory}/content/relay.phscene" DESTINATION "content" COMPONENT BeaconRelayRuntime)
