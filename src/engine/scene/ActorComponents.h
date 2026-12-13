#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <stdexcept>
#include <cmath>
#include <nlohmann/json.hpp>

namespace engine::scene {

struct CameraActor {
    float yaw=0, pitch=-12, fieldOfView=50;
    std::string lookAt, railEnd;
    std::optional<float> railSeconds;
    bool operator==(const CameraActor&) const = default;
};
struct AreaLightActor {
    glm::vec3 rotation{55,0,0}, color{1,.79f,.57f};
    float intensity=18, range=14, width=1.2f, height=.8f;
    bool operator==(const AreaLightActor&) const = default;
};
struct StaticMesh {
    std::string asset;
    glm::vec3 half{.5f,.5f,.3f};
    float yaw=0, scale=1;
    bool solid=true;
    glm::vec3 tint{1,1,1};
    std::string material;
    float pitch=0, roll=0;
    bool operator==(const StaticMesh&) const = default;
};
// Yaw about world Y, then pitch about local X and roll about local Z.
inline glm::quat staticMeshRotation(const StaticMesh& mesh,float extraYaw=0) {
    auto rotation=glm::angleAxis(glm::radians(mesh.yaw+extraYaw),glm::vec3(0,1,0));
    if(mesh.pitch!=0) rotation*=glm::angleAxis(glm::radians(mesh.pitch),glm::vec3(1,0,0));
    if(mesh.roll!=0) rotation*=glm::angleAxis(glm::radians(mesh.roll),glm::vec3(0,0,1));
    return rotation;
}
inline bool isPrimitiveMesh(const StaticMesh& mesh) {
    return mesh.asset.starts_with("primitive/");
}
inline glm::vec3 primitiveMeshDimensions(const StaticMesh& mesh) {
    return 2.f*mesh.scale*mesh.half;
}
struct TriggerVolume {
    glm::vec3 half{1.5f,1.f,1.5f};
    std::string action="event", target;
    bool once=false, onExit=false;
    std::optional<float> radius;
    bool operator==(const TriggerVolume&) const = default;
};
struct Hinge {
    float swing=90.f, duration=.6f;
    bool automatic=true;
    bool operator==(const Hinge&) const = default;
};
struct Marker {
    std::string role="target";
    float yaw=0;
    float slot=0;
    bool operator==(const Marker&) const = default;
};
struct Emitter {
    std::string sound, effect;
    float gain=.5f, range=12.f, rate=1.f;
    bool audioEnabled=true, effectEnabled=true, looping=true, autoplay=true;
    bool operator==(const Emitter&) const = default;
};
enum class EnvironmentVolumeMode { Combined, Audio, Exposure };

struct EnvironmentVolume {
    glm::vec3 half{2,2,2};
    float exposure=0, ambientGain=.6f, priority=0;
    EnvironmentVolumeMode mode=EnvironmentVolumeMode::Combined;
    bool operator==(const EnvironmentVolume&) const = default;
};
struct SpotLightCone {
    float yaw=0, pitch=-48, innerAngle=25, outerAngle=68;
    bool operator==(const SpotLightCone&) const = default;
};
struct PointLightActor {
    glm::vec3 color{1,.85f,.65f};
    float intensity=16, range=10;
    std::optional<SpotLightCone> cone;
    bool operator==(const PointLightActor&) const = default;
};
struct DirectionalLightActor {
    glm::vec3 color{1,.90f,.76f};
    float intensity=1.1f, yaw=30, elevation=55;
    bool operator==(const DirectionalLightActor&) const = default;
};
struct SkyLightActor {
    glm::vec3 color{.68f,.82f,1};
    float intensity=.25f;
    bool operator==(const SkyLightActor&) const = default;
};
struct FogVolume {
    glm::vec3 half{2,1,2}, color{.82f,.88f,1};
    float density=.14f, blend=.45f, priority=2;
    bool operator==(const FogVolume&) const = default;
};
struct CharacterActor {
    std::string model;
    float capsuleRadius=.35f, capsuleHalfHeight=.9f, walkSpeed=2.3f, runSpeed=5.5f, yaw=0;
    bool pawn=false, autoPossess=false, solid=true;
    bool operator==(const CharacterActor&) const = default;
};
struct ActorComponents {
    std::optional<StaticMesh> mesh;
    std::optional<TriggerVolume> trigger;
    std::optional<Hinge> hinge;
    std::optional<Marker> marker;
    std::optional<Emitter> emitter;
    std::optional<EnvironmentVolume> environment;
    std::optional<PointLightActor> pointLight;
    std::optional<DirectionalLightActor> directionalLight;
    std::optional<SkyLightActor> skyLight;
    std::optional<FogVolume> fog;
    std::optional<CharacterActor> character;
    bool operator==(const ActorComponents&) const = default;
};

inline const char* actorType(const ActorComponents& actor) {
    if(actor.character) return actor.character->pawn?"Pawn":"Character";
    if(actor.hinge) return "Hinged Door";
    if(actor.mesh) return "Static Mesh Actor";
    if(actor.environment) {
        if(actor.environment->mode==EnvironmentVolumeMode::Audio) return "Audio Volume";
        if(actor.environment->mode==EnvironmentVolumeMode::Exposure) return "Post Process Volume";
        return "Environment Volume";
    }
    if(actor.pointLight) return actor.pointLight->cone?"Spot Light":"Point Light";
    if(actor.directionalLight) return "Directional Light";
    if(actor.skyLight) return "Sky Light";
    if(actor.fog) return "Local Fog Volume";
    if(actor.trigger) {
        if(actor.trigger->action=="camera") return "Camera Zone";
        return actor.trigger->radius?"Trigger Sphere":"Trigger Box";
    }
    if(actor.marker&&actor.marker->role=="actor") return "Actor";
    if(actor.emitter) return actor.emitter->effect.empty()?"Audio Emitter":"VFX Emitter";
    if(actor.marker&&actor.marker->role=="player") return "Player Start";
    if(actor.marker&&actor.marker->role=="npc") return "NPC Start";
    if(actor.marker&&actor.marker->role=="battle") return "Battle Marker";
    return "Target Point";
}

template<class Components, class Number, class Toggle>
void actorProperties(Components& c,Number number,Toggle toggle) {
    if(c.mesh) {
        const auto& section="Static Mesh";
        number(section,"mesh-scale","Uniform scale",c.mesh->scale,.05f,20.f,.05f);
        number(section,"mesh-yaw","Yaw (degrees)",c.mesh->yaw,-360.f,360.f,1.f);
        number(section,"mesh-pitch","Pitch (degrees)",c.mesh->pitch,-360.f,360.f,1.f);
        number(section,"mesh-roll","Roll (degrees)",c.mesh->roll,-360.f,360.f,1.f);
        const auto primitive=isPrimitiveMesh(*c.mesh);
        number(section,"collision-half-width",primitive?"Half width (m)":"Collision half width",c.mesh->half.x,.01f,30.f,.05f);
        number(section,"collision-half-height",primitive?"Half height (m)":"Collision half height",c.mesh->half.y,.01f,30.f,.05f);
        number(section,"collision-half-depth",primitive?"Half depth (m)":"Collision half depth",c.mesh->half.z,.01f,30.f,.05f);
        toggle(section,"collision","Solid collision",c.mesh->solid);
        number("Material","tint-red","Tint red",c.mesh->tint.r,0.f,1.f,.05f);
        number("Material","tint-green","Tint green",c.mesh->tint.g,0.f,1.f,.05f);
        number("Material","tint-blue","Tint blue",c.mesh->tint.b,0.f,1.f,.05f);
    }
    if(c.trigger) {
        const auto& section="Trigger";
        if(c.trigger->radius) {
            number(section,"trigger-radius","Radius (m)",*c.trigger->radius,.05f,30.f,.1f);
        } else {
            number(section,"trigger-width","Half width (m)",c.trigger->half.x,.05f,30.f,.1f);
            number(section,"trigger-height","Half height (m)",c.trigger->half.y,.05f,30.f,.1f);
            number(section,"trigger-depth","Half depth (m)",c.trigger->half.z,.05f,30.f,.1f);
        }
        toggle(section,"trigger-once","Fire once per play",c.trigger->once);
        if(c.trigger->action!="camera") toggle(section,"trigger-on-exit","Fire action on exit",c.trigger->onExit);
    }
    if(c.hinge) {
        number("Hinge","swing","Open angle (degrees)",c.hinge->swing,-170.f,170.f,1.f);
        number("Hinge","swing-seconds","Swing duration (s)",c.hinge->duration,.05f,10.f,.05f);
        toggle("Hinge","automatic","Open on approach",c.hinge->automatic);
    }
    if(c.marker) {
        number("Marker","facing","Facing (degrees)",c.marker->yaw,-360.f,360.f,1.f);
        if(c.marker->role=="battle") number("Marker","battle-slot","Battle slot",c.marker->slot,0.f,5.f,1.f);
    }
    if(c.emitter) {
        number("Sound","gain","Volume",c.emitter->gain,0.f,2.f,.05f);
        number("Sound","audio-range","Audible distance (m)",c.emitter->range,.5f,80.f,.5f);
        toggle("Sound","audio-enabled","Sound enabled",c.emitter->audioEnabled);
        toggle("Sound","looping","Loop sound",c.emitter->looping);
        toggle("Emitter","autoplay","Activate in Play",c.emitter->autoplay);
        number("Effect","effect-rate","Emission multiplier",c.emitter->rate,0.f,5.f,.1f);
        toggle("Effect","effect-enabled","Effect enabled",c.emitter->effectEnabled);
    }
    if(c.pointLight) {
        const auto* section=c.pointLight->cone?"Spot Light":"Point Light";
        number(section,"intensity","Intensity",c.pointLight->intensity,0.f,200.f,1.f);
        number(section,"range","Range (m)",c.pointLight->range,.5f,60.f,.5f);
        number(section,"red","Red",c.pointLight->color.r,0.f,1.f,.05f);
        number(section,"green","Green",c.pointLight->color.g,0.f,1.f,.05f);
        number(section,"blue","Blue",c.pointLight->color.b,0.f,1.f,.05f);
        if(auto& cone=c.pointLight->cone;cone) {
            number(section,"spot-yaw","Yaw (degrees)",cone->yaw,-360.f,360.f,1.f);
            number(section,"spot-pitch","Pitch (degrees)",cone->pitch,-89.f,89.f,1.f);
            number(section,"inner-cone","Inner cone (degrees)",cone->innerAngle,0.f,179.f,1.f);
            number(section,"outer-cone","Outer cone (degrees)",cone->outerAngle,1.f,179.f,1.f);
        }
    }
    if(c.directionalLight) {
        const auto& light="Directional Light";
        number(light,"sun-intensity","Intensity",c.directionalLight->intensity,0.f,15.f,.05f);
        number(light,"sun-yaw","Azimuth (degrees)",c.directionalLight->yaw,-360.f,360.f,1.f);
        number(light,"sun-elevation","Elevation (degrees)",c.directionalLight->elevation,0.f,89.f,1.f);
        number(light,"sun-red","Red",c.directionalLight->color.r,0.f,1.f,.05f);
        number(light,"sun-green","Green",c.directionalLight->color.g,0.f,1.f,.05f);
        number(light,"sun-blue","Blue",c.directionalLight->color.b,0.f,1.f,.05f);
    }
    if(c.skyLight) {
        const auto& light="Sky Light";
        number(light,"sky-intensity","Intensity",c.skyLight->intensity,0.f,3.f,.05f);
        number(light,"sky-red","Red",c.skyLight->color.r,0.f,1.f,.05f);
        number(light,"sky-green","Green",c.skyLight->color.g,0.f,1.f,.05f);
        number(light,"sky-blue","Blue",c.skyLight->color.b,0.f,1.f,.05f);
    }
    if(c.character) {
        const auto& capsule="Capsule";
        number(capsule,"character-radius","Radius (m)",c.character->capsuleRadius,.12f,1.5f,.05f);
        number(capsule,"character-height","Half height (m)",c.character->capsuleHalfHeight,.15f,2.5f,.05f);
        toggle(capsule,"character-solid","Solid collision while unpossessed",c.character->solid);
        number("Character","character-yaw","Facing (degrees)",c.character->yaw,-360.f,360.f,1.f);
        if(c.character->pawn) {
            number("Possession","pawn-walk-speed","Walk speed (m/s)",c.character->walkSpeed,.1f,10.f,.1f);
            number("Possession","pawn-run-speed","Run speed (m/s)",c.character->runSpeed,.2f,20.f,.1f);
            toggle("Possession","pawn-auto-possess","Use as player on Play",c.character->autoPossess);
        }
    }
    if(c.fog) {
        const auto& fog="Local Fog";
        number(fog,"fog-width","Half width (m)",c.fog->half.x,.1f,30.f,.1f);
        number(fog,"fog-height","Half height (m)",c.fog->half.y,.1f,30.f,.1f);
        number(fog,"fog-depth","Half depth (m)",c.fog->half.z,.1f,30.f,.1f);
        number(fog,"fog-density","Density",c.fog->density,0.f,2.f,.01f);
        number(fog,"fog-blend","Edge blend (m)",c.fog->blend,.05f,6.f,.05f);
        number(fog,"fog-priority","Priority",c.fog->priority,0.f,100.f,1.f);
        number(fog,"fog-red","Red",c.fog->color.r,0.f,1.f,.05f);
        number(fog,"fog-green","Green",c.fog->color.g,0.f,1.f,.05f);
        number(fog,"fog-blue","Blue",c.fog->color.b,0.f,1.f,.05f);
    }
    if(c.environment) {
        const auto* section=c.environment->mode==EnvironmentVolumeMode::Audio?"Audio Volume":
            c.environment->mode==EnvironmentVolumeMode::Exposure?"Post Process Volume":"Environment Volume";
        number(section,"volume-width","Half width (m)",c.environment->half.x,.05f,30.f,.1f);
        number(section,"volume-height","Half height (m)",c.environment->half.y,.05f,30.f,.1f);
        number(section,"volume-depth","Half depth (m)",c.environment->half.z,.05f,30.f,.1f);
        if(c.environment->mode!=EnvironmentVolumeMode::Audio)
            number(section,"exposure-compensation","Exposure compensation (EV)",c.environment->exposure,-4.f,4.f,.1f);
        if(c.environment->mode!=EnvironmentVolumeMode::Exposure)
            number(section,"ambient-gain","Ambient volume",c.environment->ambientGain,0.f,2.f,.05f);
        number(section,"volume-priority","Priority",c.environment->priority,0.f,100.f,1.f);
    }
}
inline bool actorReference(std::string_view value) {
    if(value.size()>160||value.starts_with('/')||value.find("..")!=std::string_view::npos) return false;
    for(const unsigned char c:value)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='/'||c=='-'||c=='_'||c=='.')) return false;
    return true;
}
inline void validateActorComponents(const ActorComponents& c) {
    if(!c.mesh&&!c.trigger&&!c.hinge&&!c.marker&&!c.emitter&&!c.environment&&!c.pointLight&&!c.directionalLight&&!c.skyLight&&!c.fog&&!c.character)
        throw std::runtime_error("Add at least one actor component");
    actorProperties(c,[](auto,auto id,auto,float v,float low,float high,float) {
        if(!std::isfinite(v)||v<low||v>high) throw std::runtime_error(std::string(id)+" is outside its range");
    },[](auto,auto,auto,bool) {});
    if(c.character&&(!actorReference(c.character->model)||c.character->model.empty()||
        c.character->capsuleHalfHeight<c.character->capsuleRadius||c.character->runSpeed<=c.character->walkSpeed||
        (c.character->autoPossess&&!c.character->pawn)))
        throw std::runtime_error("Choose a model, a capsule half height at least its radius, and a run speed above walk speed");
    if(c.pointLight&&c.pointLight->cone&&c.pointLight->cone->innerAngle>=c.pointLight->cone->outerAngle)
        throw std::runtime_error("Inner cone must be smaller than outer cone");
    if(c.mesh&&(c.mesh->asset.empty()||!actorReference(c.mesh->asset)||!actorReference(c.mesh->material)))
        throw std::runtime_error("Choose a valid mesh asset");
    if(c.hinge&&(!c.mesh||!c.trigger||c.trigger->radius)) throw std::runtime_error("A hinged door needs a mesh and a box trigger");
    if(c.trigger&&(!actorReference(c.trigger->target)||
        (c.trigger->action!="event"&&c.trigger->action!="camera"&&c.trigger->action!="battle"&&
         c.trigger->action!="door"&&c.trigger->action!="emitter")))
        throw std::runtime_error("Choose a valid trigger action and target");
    if(c.marker&&((c.marker->role!="player"&&c.marker->role!="npc"&&c.marker->role!="battle"&&c.marker->role!="target"&&c.marker->role!="actor")||
        c.marker->slot!=std::floor(c.marker->slot))) throw std::runtime_error("Invalid marker role or slot");
    if(c.emitter&&(!actorReference(c.emitter->sound)||!actorReference(c.emitter->effect)))
        throw std::runtime_error("Invalid audio or effect asset");
}
inline glm::vec3 actorBounds(const ActorComponents& c) {
    if(c.environment) return c.environment->half;
    if(c.fog) return c.fog->half;
    if(c.character) return {c.character->capsuleRadius,c.character->capsuleHalfHeight,c.character->capsuleRadius};
    if(c.trigger&&!c.hinge) return c.trigger->radius?glm::vec3(*c.trigger->radius):c.trigger->half;
    if(c.mesh) return c.mesh->half*c.mesh->scale;
    return {.3f,.5f,.3f};
}
inline bool actorContains(glm::vec3 position,glm::vec3 half,glm::vec3 point) {
    return glm::all(glm::lessThanEqual(glm::abs(point-position),half));
}
inline nlohmann::json encodeActorComponents(const ActorComponents& c) {
    nlohmann::json json=nlohmann::json::object();
    if(c.mesh) {
        json["mesh"]=c.mesh->asset;
        if(!c.mesh->material.empty()) json["material"]=c.mesh->material;
    }
    if(c.trigger) {
        json["trigger"]={{"action",c.trigger->action},{"target",c.trigger->target}};
        if(c.trigger->radius) json["trigger"]["shape"]="sphere";
    }
    if(c.hinge) json["hinge"]=true;
    if(c.marker) json["marker"]=c.marker->role;
    if(c.emitter) json["emitter"]={{"sound",c.emitter->sound},{"effect",c.emitter->effect}};
    if(c.environment) {
        json["environment"]=true;
        if(c.environment->mode==EnvironmentVolumeMode::Audio) json["environment_mode"]="audio";
        if(c.environment->mode==EnvironmentVolumeMode::Exposure) json["environment_mode"]="exposure";
    }
    if(c.pointLight) {
        json["point_light"]=true;
        if(c.pointLight->cone) json["spot_cone"]=true;
    }
    if(c.directionalLight) json["directional_light"]=true;
    if(c.skyLight) json["sky_light"]=true;
    if(c.fog) json["local_fog"]=true;
    if(c.character) json["character"]={{"model",c.character->model},{"pawn",c.character->pawn}};
    auto& props=json["properties"];
    props=nlohmann::json::object();
    actorProperties(c,[&](auto,auto id,auto,float v,auto,auto,auto){
        // Preserve existing yaw-only documents when an unrelated field is edited.
        if(v==0 && (std::string_view(id)=="mesh-pitch" || std::string_view(id)=="mesh-roll")) return;
        props[id]=v;
    },
        [&](auto,auto id,auto,bool v){props[id]=v;});
    return json;
}
inline ActorComponents decodeActorComponents(const nlohmann::json& json) {
    ActorComponents c;
    if(json.contains("mesh")) {
        c.mesh=StaticMesh{json.at("mesh").get<std::string>()};
        c.mesh->material=json.value("material","");
    }
    if(json.contains("trigger")) {
        const auto& t=json.at("trigger");
        c.trigger.emplace();
        c.trigger->action=t.value("action","event");
        c.trigger->target=t.value("target","");
        const auto shape=t.value("shape","box");
        if(shape=="sphere") c.trigger->radius=1.5f;
        else if(shape!="box") throw std::runtime_error("Unknown trigger shape");
    }
    if(json.value("hinge",false)) c.hinge.emplace();
    if(json.contains("marker")) c.marker=Marker{json.at("marker").get<std::string>()};
    if(json.contains("emitter")) {
        const auto& e=json.at("emitter");
        c.emitter=Emitter{e.value("sound",""),e.value("effect","")};
    }
    if(json.value("environment",false)) {
        c.environment.emplace();
        const auto mode=json.value("environment_mode","combined");
        if(mode=="audio") c.environment->mode=EnvironmentVolumeMode::Audio;
        else if(mode=="exposure") c.environment->mode=EnvironmentVolumeMode::Exposure;
        else if(mode!="combined") throw std::runtime_error("Unknown environment volume mode");
    }
    if(json.value("point_light",false)) {
        c.pointLight.emplace();
        if(json.value("spot_cone",false)) c.pointLight->cone.emplace();
    }
    if(json.value("directional_light",false)) c.directionalLight.emplace();
    if(json.value("sky_light",false)) c.skyLight.emplace();
    if(json.value("local_fog",false)) c.fog.emplace();
    if(json.contains("character")) {
        const auto& character=json.at("character");
        c.character=CharacterActor{.model=character.at("model").get<std::string>(),.pawn=character.value("pawn",false)};
    }
    if(const auto props=json.find("properties");props!=json.end()) {
        if(!props->is_object()) throw std::runtime_error("Actor properties must be an object");
        std::size_t read=0;
        const auto assign=[&](auto id,auto& v){
            if(const auto it=props->find(id);it!=props->end()) {it->get_to(v);++read;}
        };
        actorProperties(c,[&](auto,auto id,auto,float& v,auto,auto,auto){assign(id,v);},
            [&](auto,auto id,auto,bool& v){assign(id,v);});
        if(read!=props->size()) throw std::runtime_error("Unknown actor component property");
    }
    validateActorComponents(c);
    return c;
}

} // namespace engine::scene
