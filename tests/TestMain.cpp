#include <filesystem>
#include <iostream>
#include <string>

bool test_phlosion_resource_container_contract(std::string& outFail);
bool test_phlosion_cooked_model_package_contract(std::string& outFail);
bool test_phlosion_mesh_asset_contract(std::string& outFail);
bool test_phlosion_authored_scene_contract(std::string& outFail);
bool test_phlosion_environment_patch_contract(std::string& outFail);
bool test_phlosion_scene_archive_contract(std::string& outFail);
bool test_async_asset_loader_contract(std::string& outFail);
bool test_phlosion_asset_graph_loader_contract(std::string& outFail);
bool test_phlosion_archive_session_contract(std::string& outFail);
bool test_public_asset_fixture_contract(std::string& outFail);
bool test_public_asset_fixture_rendering_contract(std::string& outFail);
bool test_project_descriptor_contract(std::string& outFail);
bool test_editor_renderer_preference_contract(std::string& outFail);
bool test_camera_view_plane_pan_contract(std::string& outFail);
bool test_editor_project_plugin_contract(std::string& outFail);
bool test_editor_game_preview_routing_contract(std::string& outFail);
bool test_editor_game_preview_clock_contract(std::string& outFail);
bool test_sdl_replay_controller_isolation(std::string& outFail);
bool test_editor_asset_browser_contract(std::string& outFail);
bool test_editor_gameplay_reload(std::string& outFail);
bool test_editor_performance_contract(std::string& outFail);
bool test_world_material_profile_contract(std::string &outFail);
bool test_gltf_scene_import_contract(std::string& outFail);
bool test_gltf_material_import_contract(std::string& outFail);
bool test_gltf_texture_import_contract(std::string& outFail);
bool test_gltf_import_fixture_contract(std::string& outFail);
bool test_gltf_scene_asset_contract(std::string& outFail);
bool test_gltf_scene_renderer_contract(std::string& outFail);
bool test_model_pose_sampler_contract(std::string& outFail);
bool test_animation_blend_contract(std::string& outFail);
bool test_animation_state_machine_contract(std::string& outFail);
bool test_model_cache_animation_contract(std::string& outFail);
bool test_animation_fixture_contract(std::string& outFail);
bool test_material_fixture_contract(std::string& outFail);
bool test_scene_fixture_contract(std::string& outFail);
bool test_gltf_scene_session_contract(std::string& outFail);
bool test_world_resource_scope_contract(std::string& outFail);
bool test_scene_lifecycle_contract(std::string& outFail);

int main(int argc, char** argv) {
    // A real child process for reload launcher tests; avoids shell-specific
    // argument parsing and verifies ordinary executable argument boundaries.
    if (argc == 4 && std::string(argv[1]) == "--reload-child") {
        std::cout << argv[3] << '\n';
        std::cerr << std::filesystem::current_path().string() << '\n';
        return std::stoi(argv[2]);
    }
    struct TestCase {
        const char* name;
        bool (*run)(std::string&);
    };

    const TestCase tests[] = {
        {"world_material_profile_contract", &test_world_material_profile_contract},
        {"phlosion_resource_container_contract", &test_phlosion_resource_container_contract},
        {"phlosion_cooked_model_package_contract", &test_phlosion_cooked_model_package_contract},
        {"phlosion_mesh_asset_contract", &test_phlosion_mesh_asset_contract},
        {"phlosion_authored_scene_contract", &test_phlosion_authored_scene_contract},
        {"phlosion_environment_patch_contract", &test_phlosion_environment_patch_contract},
        {"phlosion_scene_archive_contract", &test_phlosion_scene_archive_contract},
        {"async_asset_loader_contract", &test_async_asset_loader_contract},
        {"phlosion_asset_graph_loader_contract", &test_phlosion_asset_graph_loader_contract},
        {"phlosion_archive_session_contract", &test_phlosion_archive_session_contract},
        {"public_asset_fixture_contract", &test_public_asset_fixture_contract},
        {"public_asset_fixture_rendering_contract",
         &test_public_asset_fixture_rendering_contract},
        {"project_descriptor_contract", &test_project_descriptor_contract},
        {"editor_renderer_preference_contract", &test_editor_renderer_preference_contract},
        {"camera_view_plane_pan_contract", &test_camera_view_plane_pan_contract},
        {"editor_project_plugin_contract", &test_editor_project_plugin_contract},
        {"editor_game_preview_routing_contract", &test_editor_game_preview_routing_contract},
        {"editor_game_preview_clock_contract", &test_editor_game_preview_clock_contract},
        {"sdl_replay_controller_isolation", &test_sdl_replay_controller_isolation},
        {"editor_asset_browser_contract", &test_editor_asset_browser_contract},
        {"editor_gameplay_reload", &test_editor_gameplay_reload},
        {"editor_performance_contract", &test_editor_performance_contract},
        {"gltf_scene_import_contract", &test_gltf_scene_import_contract},
        {"gltf_material_import_contract", &test_gltf_material_import_contract},
        {"gltf_texture_import_contract", &test_gltf_texture_import_contract},
        {"gltf_import_fixture_contract", &test_gltf_import_fixture_contract},
        {"gltf_scene_asset_contract", &test_gltf_scene_asset_contract},
        {"gltf_scene_renderer_contract", &test_gltf_scene_renderer_contract},
        {"model_pose_sampler_contract", &test_model_pose_sampler_contract},
        {"animation_blend_contract", &test_animation_blend_contract},
        {"animation_state_machine_contract", &test_animation_state_machine_contract},
        {"model_cache_animation_contract", &test_model_cache_animation_contract},
        {"animation_fixture_contract", &test_animation_fixture_contract},
        {"material_fixture_contract", &test_material_fixture_contract},
        {"scene_fixture_contract", &test_scene_fixture_contract},
        {"gltf_scene_session_contract", &test_gltf_scene_session_contract},
        {"world_resource_scope_contract", &test_world_resource_scope_contract},
        {"scene_lifecycle_contract", &test_scene_lifecycle_contract},
    };

    bool passed = true;
    for (const TestCase& test : tests) {
        std::string failure;
        if (test.run(failure)) {
            std::cout << "[PASS] " << test.name << '\n';
            continue;
        }
        passed = false;
        std::cerr << "[FAIL] " << test.name << ": " << failure << '\n';
    }
    return passed ? 0 : 1;
}
