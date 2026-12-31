#pragma once
// The placement editor's still body and weapons, and the software renderer that draws them. Engine-free: the game side
// (Holsters.cpp) fills a Body from a rig's skeleton and body meshes, the preview from a file.
#include "HolsterRules.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace b21hs::mannequin {
using rules::Frame;
using rules::Vec3;

struct Mesh {
    std::vector<Vec3> points, normals;
    std::vector<std::uint32_t> triangles;  // three points each
};

struct Bone {
    std::string name;
    int parent{ -1 };  // always before its children
    Frame local, world;
};

// One body mesh as its file has it: each point follows up to four bones.
struct Shape {
    struct SkinBone {
        std::string name;
        Frame bind;  // mesh space -> the bone's space
    };
    struct Weights {
        std::array<std::uint8_t, 4> bone{};  // into `skin`
        std::array<float, 4> weight{};
    };
    std::vector<Vec3> points;
    std::vector<Weights> weights;
    std::vector<SkinBone> skin;
    std::vector<std::uint32_t> triangles;
};

struct Body {
    std::vector<Bone> bones;
    std::vector<Shape> shapes;
    Mesh posed;  // Pose() makes it
    Vec3 low, high;
};

struct Weapon {
    Mesh mesh;
    rules::Sphere bound;
    rules::Adjust rule;  // the catalog's own offset for this weapon
};

// What the actors nearby carry, by class, and their items, by placement key.
struct Weapons {
    std::unordered_map<rules::Class, Weapon> classes;
    std::unordered_map<std::string, Weapon> items;
};

// Stands the body upright in its skeleton's own pose.
void Pose(Body& body);
int FindBone(const Body& body, std::string_view name);
// The body points a weapon on `bone` rests on, in that bone's space: as the holsters read worn meshes on an actor.
std::vector<Vec3> RestPoints(const Body& body, std::string_view bone);
// Smooth normals; points that share a place share a normal, so texture seams do not show.
void AddNormals(Mesh& mesh);
// A plain shape of the right kind and size, for a spot whose weapon nobody nearby carries.
const Weapon& StandIn(rules::Class cls);

// An orthographic camera looking at `centre`. The body faces +Y: yaw 0 sees its front, 90 its right side.
struct Camera {
    float yaw{}, pitch{};  // degrees
    Vec3 centre;
    float scale{ 1.0F };  // pixels per unit
    bool operator==(const Camera&) const = default;

    Vec3 Toward() const;  // unit, from the body to the viewer
    Vec3 Right() const;
    Vec3 Up() const;
    // `offset` on the screen in pixels, y down; z grows toward the viewer.
    Vec3 Seen(Vec3 offset) const;
};

struct Image {
    int width{}, height{};
    std::vector<std::uint32_t> colour;  // 0xAABBGGRR
    std::vector<float> depth;
    std::vector<std::uint8_t> id;

    void Clear(int w, int h, std::uint32_t background);
    void Draw(const Camera& camera, const Mesh& mesh, const Frame& place, Vec3 colour, std::uint8_t id);
    // Half the size, each pixel the mean of four.
    std::vector<std::uint32_t> Halved() const;
};

}  // namespace b21hs::mannequin
