#pragma once
// The placement editor under MOD SETTINGS > Holsters: a still body to drag the weapons on, and the sliders. Engine-free:
// it reads and writes through holsters::editor, which the preview replaces.
#include "Holsters.h"
#include "Mannequin.h"

#include "fusionui/FusionUI.h"
#include "fusionui/Texture.h"

#include <imgui.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace b21hs::settings {

class EditorPanel
{
public:
    void Draw(const fusionui::FrameContext& frame);
    void OnDeviceLost() { picture = {}, drawn = {}; }

    mannequin::Camera camera{ .yaw = 150, .pitch = 10 };
    std::string rig, key;

private:
    enum class Drag { None, Orbit, Pan, Free, Arrow, Ring };

    // One placement of the rig on the body.
    struct Spot {
        holsters::editor::Entry entry;
        const mannequin::Weapon* weapon{};
        rules::Frame bone;     // world
        rules::Frame weaponAt; // world
        rules::Vec3 anchor;    // world: what the weapon turns about
        bool resting{};
        bool placed{};         // the body has its bone
        bool shown{};
    };
    // What the picture was drawn from.
    struct Drawn {
        mannequin::Camera camera;
        int width{}, height{};
        std::string key;
        std::shared_ptr<const mannequin::Body> body;
        std::shared_ptr<const mannequin::Weapons> weapons;
        std::vector<rules::Placement> placements;
        bool operator==(const Drawn&) const = default;
    };

    void Body(const fusionui::FrameContext& frame, const std::vector<holsters::editor::Entry>& entries);
    void Arrange(const std::vector<holsters::editor::Entry>& entries);
    void Render(const fusionui::FrameContext& frame);
    void Pull(ImVec2 moved);
    static void Hint();
    void Sliders(holsters::editor::Entry entry);

    std::string status;
    std::vector<Spot> spots;
    Drawn drawn;
    fusionui::Texture picture;
    mannequin::Image layer, image;  // the body alone, and with the weapons
    Drawn layered;
    std::map<std::string, std::vector<rules::Vec3>> restPoints;  // by bone, for `drawn.body`
    float zoom{ 1.0F };
    bool centred{};
    Drag drag{};
    int axis{};
    rules::Vec3 tangent;  // on the screen, pixels per radian
    holsters::editor::Entry grabbed;
    mannequin::Camera grabbedCamera;
    std::map<std::string, rules::Placement> before;  // by "rig\nkey": ahead of its last drag
};

}  // namespace b21hs::settings
