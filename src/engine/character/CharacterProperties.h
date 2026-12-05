#pragma once

#include "engine/camera/ExplorationCamera.h"
#include "engine/collision/CharacterController.h"

#include <algorithm>
#include <array>
#include <string_view>
#include <type_traits>
#include <variant>

namespace engine::character {

struct CharacterTuning {
    collision::CharacterSettings controller;
    camera::ExplorationCameraSettings camera;
    float capsuleHalfHeight = controller.radius + controller.cylinderHalfHeight;
};

struct CharacterProperty {
    const char* id;
    const char* section;
    const char* label;
    float minimum, maximum, step;
    using ControllerMember = float collision::CharacterSettings::*;
    using CameraMember = float camera::ExplorationCameraSettings::*;
    using PivotMember = float glm::vec3::*;
    using Member = std::variant<ControllerMember, CameraMember, PivotMember, float CharacterTuning::*>;
    Member member;
    bool angleDegrees = false;
};

inline constexpr char capsuleSection[] = "Capsule Collision";
inline constexpr char movementSection[] = "Character Movement";
inline constexpr char springArmSection[] = "Spring Arm";
inline constexpr char cameraSection[] = "Follow Camera";
inline constexpr std::array characterProperties{
    CharacterProperty{"capsule-radius",capsuleSection,"Radius (m)",.10f,.65f,.01f,&collision::CharacterSettings::radius},
    CharacterProperty{"capsule-half-height",capsuleSection,"Half height (m)",.50f,1.35f,.01f,&CharacterTuning::capsuleHalfHeight},
    CharacterProperty{"walk-speed",movementSection,"Walk speed (m/s)",.1f,12,.1f,&collision::CharacterSettings::walkSpeed},
    CharacterProperty{"run-speed",movementSection,"Run speed (m/s)",.2f,20,.1f,&collision::CharacterSettings::runSpeed},
    CharacterProperty{"gravity",movementSection,"Gravity (m/s^2)",0,40,.1f,&collision::CharacterSettings::gravity},
    CharacterProperty{"terminal-speed",movementSection,"Terminal fall speed (m/s)",1,100,1,&collision::CharacterSettings::terminalFallSpeed},
    CharacterProperty{"floor-angle",movementSection,"Walkable floor angle (degrees)",1,80,1,&collision::CharacterSettings::maxSlopeDegrees},
    CharacterProperty{"step-height",movementSection,"Max step height (m)",0,1,.01f,&collision::CharacterSettings::stepHeight},
    CharacterProperty{"floor-snap",movementSection,"Floor snap distance (m)",0,.5f,.01f,&collision::CharacterSettings::floorSnapDistance},
    CharacterProperty{"pivot-x",springArmSection,"Pivot offset X (m)",-3,3,.05f,&glm::vec3::x},
    CharacterProperty{"pivot-height",springArmSection,"Pivot offset height (m)",-1,3,.05f,&glm::vec3::y},
    CharacterProperty{"pivot-z",springArmSection,"Pivot offset Z (m)",-3,3,.05f,&glm::vec3::z},
    CharacterProperty{"min-boom",springArmSection,"Minimum zoom distance (m)",.1f,30,.1f,&camera::ExplorationCameraSettings::minDistance},
    CharacterProperty{"max-boom",springArmSection,"Maximum zoom distance (m)",.5f,60,.1f,&camera::ExplorationCameraSettings::maxDistance},
    CharacterProperty{"boom-length",springArmSection,"Target arm length (m)",.5f,30,.1f,&camera::ExplorationCameraSettings::desiredDistance},
    CharacterProperty{"boom-yaw",springArmSection,"Starting yaw (degrees)",-180,180,1,&camera::ExplorationCameraSettings::initialYawRadians,true},
    CharacterProperty{"boom-pitch",springArmSection,"Starting pitch (degrees)",-80,80,1,&camera::ExplorationCameraSettings::initialPitchRadians,true},
    CharacterProperty{"follow-lag",springArmSection,"Follow half-life (s)",0,2,.01f,&camera::ExplorationCameraSettings::followHalfLifeSeconds},
    CharacterProperty{"recovery-lag",springArmSection,"Obstruction recovery half-life (s)",0,2,.01f,&camera::ExplorationCameraSettings::recoveryHalfLifeSeconds},
    CharacterProperty{"probe-radius",springArmSection,"Collision probe radius (m)",.01f,1,.01f,&camera::ExplorationCameraSettings::probeRadius},
    CharacterProperty{"probe-margin",springArmSection,"Collision margin (m)",0,.5f,.01f,&camera::ExplorationCameraSettings::safetyMargin},
    CharacterProperty{"fov",cameraSection,"Vertical field of view (degrees)",15,110,1,&camera::ExplorationCameraSettings::verticalFovDegrees},
    CharacterProperty{"near-plane",cameraSection,"Near clip (m)",.01f,2,.01f,&camera::ExplorationCameraSettings::nearPlane},
    CharacterProperty{"far-plane",cameraSection,"Far clip (m)",10,1000,5,&camera::ExplorationCameraSettings::farPlane},
};

inline const CharacterProperty* findCharacterProperty(std::string_view id) {
    const auto prop=std::ranges::find_if(characterProperties,[id](const auto& item){return item.id==id;});
    return prop==characterProperties.end()?nullptr:&*prop;
}

template<class Tuning>
decltype(auto) characterPropertyValue(Tuning& tuning,const CharacterProperty& property) {
    return std::visit([&](auto member)->decltype(auto) {
        using Member=decltype(member);
        if constexpr(std::is_same_v<Member, CharacterProperty::ControllerMember>) return (tuning.controller.*member);
        else if constexpr(std::is_same_v<Member, CharacterProperty::CameraMember>) return (tuning.camera.*member);
        else if constexpr(std::is_same_v<Member, CharacterProperty::PivotMember>) return (tuning.camera.pivotOffset.*member);
        else return (tuning.*member);
    },property.member);
}

} // namespace engine::character
