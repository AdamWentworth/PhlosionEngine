#ifdef NDEBUG
#undef NDEBUG
#endif

#include "engine/collision/ClothPatch.h"

#include <array>
#include <cassert>
#include <cmath>

#include <glm/geometric.hpp>

using engine::collision::ClothCapsule;
using engine::collision::ClothPatch;

int main() {
    std::array<glm::vec3, 3> rest{{{0.f, 1.f, 0.f}, {0.f, .8f, 0.f}, {0.f, .6f, 0.f}}};
    ClothPatch coat({0.f, .08f, .12f}, {{0,1,.9f},{1,2,.9f},{0,2,.12f}});
    ClothPatch other({0.f, .08f, .12f}, {{0,1,.9f},{1,2,.9f},{0,2,.12f}});
    coat.reset(rest);
    other.reset(rest);
    for (int frame = 0; frame != 240; ++frame) {
        const float shift = frame < 35 ? frame * .012f : (frame < 70 ? .42f - (frame - 35) * .008f : .14f);
        for (auto& p : rest) p.x = shift;
        for (auto* patch : {&coat, &other}) {
            patch->advance(1.f / 60.f, rest, {}, {0.f, -2.f, .6f});
            assert(patch->positions()[0] == rest[0]);
            assert(patch->metrics().peakPinError == 0.f);
            assert(patch->metrics().peakTravelRatio < 1.00002f);
            assert(patch->metrics().peakEdgeStrain < .10f);
        }
        assert(coat.positions()[2] == other.positions()[2]);
        if (frame == 36) assert(glm::length(coat.positions()[2] - rest[2]) > .01f);
    }
    const auto old = coat.positions()[2];
    const auto pivot = rest[0];
    const glm::mat3 turn(-1.f,0.f,0.f, 0.f,1.f,0.f, 0.f,0.f,-1.f);
    coat.transport(pivot, turn);
    assert(glm::length(coat.positions()[2] - (pivot + turn * (old - pivot))) < 1.e-6f);
    coat.transport(pivot, turn);
    assert(glm::length(coat.positions()[2] - old) < 1.e-6f);
    const auto settled = coat.positions()[2];
    for (int i = 0; i < 30; ++i) coat.advance(1.f / 60.f, rest, {}, {0.f,-2.f,.6f});
    assert(glm::length(coat.positions()[2] - settled) < .001f);
    rest[0].x += 2.f;
    coat.reset(rest);
    assert(coat.positions()[0] == rest[0] && coat.metrics().peakOffset == 0.f);

    ClothPatch contact({.15f}, {});
    const std::array<glm::vec3, 1> inside{{{.01f, .4f, 0.f}}};
    const std::array<ClothCapsule, 1> leg{{{{0.f,.3f,0.f},{0.f,.5f,0.f},.07f}}};
    contact.reset(inside);
    contact.advance(1.f / 60.f, inside, leg, {});
    assert(contact.metrics().contacts == 1);
    assert(contact.positions()[0].x >= .0699f);
    const std::array<glm::vec3, 1> outside{{{.08f,.4f,0.f}}};
    const glm::vec3 checked = engine::collision::limitClothSkinDisplacement({-.05f,0.f,.03f}, outside, leg, .005f);
    assert(checked.x >= -.005001f && std::abs(checked.z - .03f) < 1.e-6f);
    const glm::vec3 shortened = engine::collision::limitClothSkinDisplacement(
        {-.05f,0.f,.03f}, outside, leg, .005f, true);
    assert(std::abs(shortened.x + .005f) < 1.e-6f && std::abs(shortened.z - .003f) < 1.e-6f);
    const glm::vec3 free = engine::collision::limitClothSkinDisplacement({.05f,0.f,.03f}, inside, leg, .005f);
    assert(free.x > .04999f);

    engine::collision::ClothPatchSettings preserve;
    preserve.preserveAuthoredContact = true;
    ClothPatch fitted({.15f}, {}, preserve);
    fitted.reset(inside);
    fitted.advance(1.f / 60.f, inside, leg, {});
    assert(fitted.metrics().contacts == 0);
    assert(fitted.positions()[0] == inside[0]);

    // A correction from the first sphere can push a particle inside the
    // second. It must be tested at the new position in the very same pass.
    engine::collision::ClothPatchSettings once;
    once.iterations = once.substeps = 1;
    const std::array<glm::vec3, 1> close{{{.02f, 0.f, 0.f}}};
    std::array<ClothCapsule, 64> contacts;
    contacts.fill({{1, 2, 3}, {2, 1, 4}, .05f});
    contacts.front() = {{0, 0, 0}, {0, 0, 0}, .08f};
    contacts.back() = {{.12f, .1f, 0}, {.12f, -.1f, 0}, .06f};
    ClothPatch sweep({.2f}, {}, once);
    sweep.reset(close);
    sweep.advance(1.f / 60.f, close, contacts, {});
    assert(std::abs(sweep.positions()[0].x - .06f) < 1.e-6f && sweep.metrics().contacts == 1);

    ClothPatch translating({.12f}, {});
    std::array<glm::vec3, 1> direction{{{0.f, 0.f, 0.f}}};
    translating.reset(direction);
    for (int frame = 0; frame < 300; ++frame) {
        direction[0].x += .05f;
        translating.advance(1.f / 60.f, direction, {}, {});
    }
    assert(glm::length(translating.positions()[0] - direction[0]) < .001f);

    ClothPatch everyTick({0.f, .12f}, {{0, 1, .85f}});
    ClothPatch catchUp({0.f, .12f}, {{0, 1, .85f}});
    const std::array<glm::vec3, 2> start{{{0.f, 1.f, 0.f}, {0.f, .7f, 0.f}}};
    constexpr float tick = 1.f / 60.f;
    const glm::vec3 gravity{0.f, -2.5f, .3f};
    everyTick.reset(start);
    catchUp.reset(start);
    auto mid = start, end = start;
    for (int frame = 0; frame < 120; frame += 2) {
        for (std::size_t i = 0; i < start.size(); ++i) {
            mid[i].x = (frame + 1) * .012f;
            end[i].x = (frame + 2) * .012f;
        }
        everyTick.advance(tick, mid, {}, gravity);
        everyTick.advance(tick, end, {}, gravity);
        catchUp.advance(tick, end, {}, gravity, 2);
        assert(catchUp.positions()[0] == end[0]);
        assert(glm::length(catchUp.positions()[1] - everyTick.positions()[1]) < 1.e-5f);
    }
}
