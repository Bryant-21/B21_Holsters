#include "EditorPanel.h"

#include "UiText.h"

#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <algorithm>
#include <cmath>

namespace b21hs::settings {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using holsters::editor::Entry;
using rules::Dot;
using rules::Vec3;

constexpr std::uint8_t kBodyId = 255;
constexpr std::array<Vec3, 3> kAxes{ { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
constexpr std::array<ImU32, 3> kAxisColours{ IM_COL32(232, 84, 84, 255), IM_COL32(96, 208, 96, 255), IM_COL32(92, 148, 255, 255) };
constexpr ImU32 kPicked = IM_COL32(255, 196, 64, 255);
constexpr int kRingPoints = 48;
constexpr float kRadians = 3.14159265358979F / 180.0F;

float Length(ImVec2 v)
{
    return std::sqrt(v.x * v.x + v.y * v.y);
}

float ToSegment(ImVec2 p, ImVec2 a, ImVec2 b)
{
    const ImVec2 ab{ b.x - a.x, b.y - a.y }, ap{ p.x - a.x, p.y - a.y };
    const float along = std::clamp((ap.x * ab.x + ap.y * ab.y) / std::max(1e-6F, ab.x * ab.x + ab.y * ab.y), 0.0F, 1.0F);
    return Length({ ap.x - ab.x * along, ap.y - ab.y * along });
}

std::string Id(const Entry& entry)
{
    return entry.rig + "\n" + entry.key;
}
}  // namespace

void EditorPanel::Draw(const fusionui::FrameContext& frame)
{
    w::Muted(i18n::Text("Third person. Changes show on every actor at once; Save writes them into the placement file they came from, or into UserEdits.json when that file is another mod's."));
    const auto entries = holsters::editor::Entries();
    if (entries.empty()) return w::EmptyState(i18n::Text("No placements loaded."));
    if (std::ranges::none_of(entries, [&](const Entry& e) { return e.rig == rig; })) rig = entries.front().rig, key.clear(), centred = false;
    if (ImGui::BeginCombo("##holsterRig", rig.c_str())) {
        for (const auto& entry : entries)
            if (entry.key == std::ranges::find(entries, entry.rig, &Entry::rig)->key && ImGui::Selectable(entry.rig.c_str(), entry.rig == rig))
                rig = entry.rig, key.clear(), centred = false;
        ImGui::EndCombo();
    }
    auto it = std::ranges::find_if(entries, [&](const Entry& e) { return e.rig == rig && e.key == key; });
    if (it == entries.end()) it = std::ranges::find(entries, rig, &Entry::rig), key = it->key;
    if (ImGui::BeginCombo("##holsterKey", key.c_str())) {
        for (const auto& entry : entries)
            if (entry.rig == rig && ImGui::Selectable(entry.key.c_str(), entry.key == key)) key = entry.key;
        ImGui::EndCombo();
    }
    Body(frame, entries);
    // A click or a drag on the body may have changed both.
    const auto now = holsters::editor::Entries();
    if (const auto chosen = std::ranges::find_if(now, [&](const Entry& e) { return e.rig == rig && e.key == key; }); chosen != now.end()) Sliders(*chosen);
}

// Puts every weapon of the rig on the body with the same maths the actors' holsters use.
void EditorPanel::Arrange(const std::vector<Entry>& entries)
{
    spots.clear();
    const auto& body = *drawn.body;
    for (const auto& entry : entries) {
        if (entry.rig != rig) continue;
        auto& spot = spots.emplace_back(Spot{ .entry = entry });
        const auto& placement = entry.placement;
        const auto cls = rules::ClassOf(entry.key);
        spot.weapon = &mannequin::StandIn(cls);
        bool carried = false;
        if (drawn.weapons) {
            if (const auto item = drawn.weapons->items.find(entry.key); item != drawn.weapons->items.end()) spot.weapon = &item->second, carried = true;
            else if (const auto real = drawn.weapons->classes.find(cls); real != drawn.weapons->classes.end()) spot.weapon = &real->second, carried = true;
        }
        const int bone = mannequin::FindBone(body, placement.bone);
        if (bone < 0) continue;
        spot.placed = true;
        // A stand-in shield or quiver would only hide the weapons on the back.
        const bool covers = cls == rules::Class::Shield || cls == rules::Class::Quiver;
        spot.shown = rules::Staged(entry.key, key) && (carried || !covers || entry.key == key);
        spot.bone = body.bones[static_cast<std::size_t>(bone)].world;
        auto local = rules::Compose(placement, &spot.weapon->rule, spot.weapon->bound);
        const Vec3 unrested = local.translate;
        auto [points, added] = restPoints.try_emplace(placement.bone);
        if (added) points->second = mannequin::RestPoints(body, placement.bone);
        spot.resting = rules::Settle(placement, spot.weapon->bound, local, [&](auto&& visit) { std::ranges::for_each(points->second, visit); }).has_value();
        spot.weaponAt = rules::Then(spot.bone, { .rotate = local.rotate, .translate = local.translate });
        spot.anchor = rules::Apply(spot.bone, placement.pos + local.translate - unrested);
    }
}

void EditorPanel::Render(const fusionui::FrameContext& frame)
{
    constexpr std::uint32_t background = IM_COL32(34, 37, 41, 255);
    Drawn bare{ .camera = drawn.camera, .width = drawn.width, .height = drawn.height, .body = drawn.body };
    if (bare != layered) {
        layer.Clear(drawn.width, drawn.height, background);
        layer.Draw(drawn.camera, drawn.body->posed, {}, { 0.62F, 0.58F, 0.53F }, kBodyId);
        layered = std::move(bare);
    }
    image = layer;
    for (std::size_t n = 0; n < spots.size() && n + 1 < kBodyId; ++n) {
        const auto& spot = spots[n];
        if (!spot.shown) continue;
        const Vec3 tint = spot.entry.key == key ? Vec3{ 1.0F, 0.77F, 0.25F } : Vec3{ 0.42F, 0.50F, 0.60F };
        image.Draw(drawn.camera, spot.weapon->mesh, spot.weaponAt, tint, static_cast<std::uint8_t>(n + 1));
    }
    const auto pixels = image.Halved();
    picture.Release();
    picture = fusionui::CreateRgbaTexture(frame.d3d, image.width / 2, image.height / 2, reinterpret_cast<const std::uint8_t*>(pixels.data())).value_or(fusionui::Texture{});
}

// The drag so far, always from where it started, so nothing drifts.
void EditorPanel::Pull(ImVec2 moved)
{
    if (drag == Drag::Orbit) {
        camera.yaw = std::remainder(grabbedCamera.yaw + moved.x * 0.4F, 360.0F);
        camera.pitch = std::clamp(grabbedCamera.pitch + moved.y * 0.4F, -85.0F, 85.0F);
        return;
    }
    const Vec3 across = camera.Right() * (moved.x / camera.scale) - camera.Up() * (moved.y / camera.scale);
    if (drag == Drag::Pan) {
        camera.centre = grabbedCamera.centre - across;
        return;
    }
    const auto spot = std::ranges::find_if(spots, [&](const Spot& s) { return s.entry.rig == grabbed.rig && s.entry.key == grabbed.key; });
    if (spot == spots.end()) return;
    auto entry = grabbed;
    if (drag == Drag::Ring) {
        const float angle = (moved.x * tangent.x + moved.y * tangent.y) / Dot(tangent, tangent);
        entry.placement = rules::Turned(grabbed.placement, rules::IntoBone(spot->bone, kAxes[static_cast<std::size_t>(axis)]) * spot->bone.scale, angle);
    } else {
        Vec3 delta = across;
        if (drag == Drag::Arrow) {
            const Vec3 unit = kAxes[static_cast<std::size_t>(axis)], seen = camera.Seen(unit);
            delta = unit * ((moved.x * seen.x + moved.y * seen.y) / (seen.x * seen.x + seen.y * seen.y));
        }
        entry.placement = rules::Moved(grabbed.placement, rules::IntoBone(spot->bone, delta), spot->resting);
    }
    if (entry.placement != spot->entry.placement) holsters::editor::Preview(entry);
}

void EditorPanel::Body(const fusionui::FrameContext& frame, const std::vector<Entry>& entries)
{
    const auto stage = holsters::editor::Stage(rig);
    if (!stage.body) {
        drag = Drag::None;
        return w::Muted(stage.missing ? i18n::Text("No body for this rig is in your load order. The sliders below still work.") : i18n::Text("Loading the body..."));
    }
    const auto& body = *stage.body;
    const struct { std::string label; float yaw; } views[]{ { i18n::Text("Front"), 0 }, { i18n::Text("Back"), 180 }, { i18n::Text("Left side"), -90 }, { i18n::Text("Right side"), 90 } };
    for (const auto& view : views) {
        if (w::Button(view.label.c_str())) camera.yaw = view.yaw, camera.pitch = 0, centred = false;
        ImGui::SameLine();
    }
    const auto undo = before.find(rig + "\n" + key);
    if (w::Button(i18n::Text("Undo drag").c_str(), undo != before.end())) {
        if (auto entry = std::ranges::find_if(entries, [&](const Entry& e) { return e.rig == rig && e.key == key; }); entry != entries.end()) {
            auto restored = *entry;
            restored.placement = undo->second;
            holsters::editor::Preview(restored);
        }
        before.erase(undo);
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size{ std::max(theme::Px(320), ImGui::GetContentRegionAvail().x), theme::Px(560) };
    if (!centred) camera.centre = (body.low + body.high) * 0.5F, zoom = 1, centred = true;
    camera.scale = zoom * size.y * 0.92F / std::max(1.0F, body.high.z - body.low.z);
    const ImVec2 middle{ origin.x + size.x / 2, origin.y + size.y / 2 };
    const auto at = [&](Vec3 point) { const Vec3 seen = camera.Seen(point - camera.centre); return ImVec2{ middle.x + seen.x, middle.y + seen.y }; };

    ImGui::InvisibleButton("##holsterBody", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const auto& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    if (hovered) {
        // The page scrolls on the wheel otherwise.
        ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
        if (io.MouseWheel != 0) zoom = std::clamp(zoom * std::pow(1.15F, io.MouseWheel), 0.5F, 8.0F);
    }

    // At twice the panel's pixels for smooth edges, within reason on a 4K screen.
    const float density = std::min(2.0F, 1600.0F / size.y);
    Drawn want{ .camera = camera, .width = static_cast<int>(size.x * density) & ~1, .height = static_cast<int>(size.y * density) & ~1, .key = key, .body = stage.body, .weapons = stage.weapons };
    want.camera.scale *= density;
    for (const auto& entry : entries)
        if (entry.rig == rig) want.placements.push_back(entry.placement);
    if (want != drawn || !picture) {
        if (want.body != drawn.body) restPoints.clear();
        drawn = std::move(want);
        Arrange(entries);
        Render(frame);
    }

    auto* list = ImGui::GetWindowDrawList();
    const ImVec2 end{ origin.x + size.x, origin.y + size.y };
    if (picture) list->AddImage(picture.Id(), origin, end);
    list->AddRect(origin, end, ImGui::GetColorU32(ImGuiCol_Border));
    list->PushClipRect(origin, end, true);

    // Names down both edges, each with a line to its spot.
    const float row = theme::Px(24), pad = theme::Px(10);
    std::array<std::vector<const Spot*>, 2> sides;
    for (const auto& spot : spots)
        if (spot.placed) sides[at(spot.anchor).x > middle.x].push_back(&spot);
    // A pile on one side spills over, so both columns fit.
    for (const std::size_t side : { 0, 1 }) {
        auto &full = sides[side], &other = sides[1 - side];
        std::ranges::stable_sort(full, {}, [&](const Spot* s) { return std::abs(at(s->anchor).x - middle.x); });
        while (full.size() > other.size() + 1) other.push_back(full.front()), full.erase(full.begin());
    }
    const float reach = std::min(size.x / 2 - pad, theme::Px(400));
    const Spot* pointed = nullptr;
    const Spot* selected = nullptr;
    for (const std::size_t side : { 0, 1 }) {
        auto& column = sides[side];
        std::ranges::stable_sort(column, {}, [&](const Spot* s) { return at(s->anchor).y; });
        float y = middle.y - row * static_cast<float>(column.size()) / 2;
        for (const auto* spot : column) {
            const auto& name = spot->entry.key;
            const bool chosen = name == key;
            if (chosen) selected = spot;
            const ImVec2 text = ImGui::CalcTextSize(name.c_str()), dot = at(spot->anchor);
            const float x = side ? middle.x + reach - text.x : middle.x - reach;
            const bool over = hovered && mouse.y >= y && mouse.y < y + row && mouse.x >= x - pad && mouse.x <= x + text.x + pad;
            if (over || (hovered && Length({ mouse.x - dot.x, mouse.y - dot.y }) < theme::Px(8))) pointed = spot;
            const auto colour = chosen ? kPicked : ImGui::GetColorU32(ImGuiCol_Text, pointed == spot ? 1.0F : 0.75F);
            list->AddLine({ side ? x - theme::Px(6) : x + text.x + theme::Px(6), y + row / 2 }, dot, (colour & ~IM_COL32_A_MASK) | (chosen ? 0xC0U : 0x48U) << IM_COL32_A_SHIFT);
            list->AddRectFilled({ x - theme::Px(5), y + theme::Px(1) }, { x + text.x + theme::Px(5), y + row - theme::Px(1) }, IM_COL32(0, 0, 0, 150), theme::Px(3));
            list->AddText({ x, y + (row - text.y) / 2 }, colour, name.c_str());
            list->AddCircleFilled(dot, theme::Px(chosen ? 5.5F : 4.0F), colour);
            list->AddCircle(dot, theme::Px(chosen ? 5.5F : 4.0F), IM_COL32(0, 0, 0, 200));
            y += row;
        }
    }

    // The selected weapon's arrows and rings, along the body's own left-right, front-back and up.
    Drag aimed = Drag::None;
    int aimedAxis = 0;
    Vec3 aimedTangent;
    if (selected) {
        const float arm = theme::Px(92) / camera.scale, radius = theme::Px(62) / camera.scale;
        const ImVec2 hub = at(selected->anchor);
        float best = theme::Px(7);
        const bool busy = drag != Drag::None;
        std::array<std::array<ImVec2, kRingPoints>, 3> rings;
        std::array<ImVec2, 3> tips;
        std::array<bool, 3> flat{};
        float bestArrow = best;
        for (std::size_t a = 0; a < 3; ++a) {
            const Vec3 u = kAxes[(a + 1) % 3], v = kAxes[(a + 2) % 3];
            for (int n = 0; n < kRingPoints; ++n) {
                const float angle = static_cast<float>(n) * 360.0F / kRingPoints * kRadians;
                rings[a][static_cast<std::size_t>(n)] = at(selected->anchor + (u * std::cos(angle) + v * std::sin(angle)) * radius);
            }
            // Seen edge on, a ring lies over two of the arrows.
            flat[a] = std::abs(Dot(kAxes[a], camera.Toward())) < 0.12F;
            for (int n = 0; hovered && !busy && !flat[a] && n < kRingPoints; ++n) {
                const auto from = rings[a][static_cast<std::size_t>(n)], to = rings[a][static_cast<std::size_t>((n + 1) % kRingPoints)];
                const float distance = ToSegment(mouse, from, to);
                if (distance >= best) continue;
                best = distance, aimed = Drag::Ring, aimedAxis = static_cast<int>(a);
                const float angle = (static_cast<float>(n) + 0.5F) * 360.0F / kRingPoints * kRadians;
                aimedTangent = camera.Seen((v * std::cos(angle) - u * std::sin(angle)) * radius);
                aimedTangent.z = 0;
            }
            tips[a] = at(selected->anchor + kAxes[a] * arm);
            // An arrow pointing at the viewer cannot be pulled.
            const ImVec2 shaft{ tips[a].x - hub.x, tips[a].y - hub.y };
            if (hovered && !busy && Length(shaft) > theme::Px(20)) {
                const ImVec2 start{ hub.x + shaft.x * 0.2F, hub.y + shaft.y * 0.2F };
                if (const float distance = ToSegment(mouse, start, tips[a]); distance < bestArrow) bestArrow = distance, best = 0, aimed = Drag::Arrow, aimedAxis = static_cast<int>(a);
            }
        }
        // A ring seen edge on has ends that stand still on the screen: a pull there still turns it.
        if (const float still = std::sqrt(Dot(aimedTangent, aimedTangent)); aimed == Drag::Ring && still < theme::Px(16))
            aimedTangent = still > 0.1F ? aimedTangent * (theme::Px(16) / still) : Vec3{ theme::Px(16), 0, 0 };
        for (std::size_t a = 0; a < 3; ++a) {
            const auto live = [&](Drag kind) { return busy ? drag == kind && axis == static_cast<int>(a) : aimed == kind && aimedAxis == static_cast<int>(a); };
            if (!flat[a] || live(Drag::Ring)) list->AddPolyline(rings[a].data(), kRingPoints, live(Drag::Ring) ? IM_COL32_WHITE : (kAxisColours[a] & ~IM_COL32_A_MASK) | 0xB0U << IM_COL32_A_SHIFT,
                ImDrawFlags_Closed, theme::Px(live(Drag::Ring) ? 3.0F : 1.8F));
            const ImVec2 shaft{ tips[a].x - hub.x, tips[a].y - hub.y };
            const float length = Length(shaft);
            if (length <= theme::Px(20)) continue;
            const auto colour = live(Drag::Arrow) ? IM_COL32_WHITE : kAxisColours[a];
            const ImVec2 unit{ shaft.x / length, shaft.y / length };
            const float head = theme::Px(12);
            const ImVec2 neck{ tips[a].x - unit.x * head, tips[a].y - unit.y * head };
            list->AddLine(hub, neck, colour, theme::Px(live(Drag::Arrow) ? 4.0F : 2.6F));
            list->AddTriangleFilled(tips[a], { neck.x - unit.y * head * 0.5F, neck.y + unit.x * head * 0.5F }, { neck.x + unit.y * head * 0.5F, neck.y - unit.x * head * 0.5F }, colour);
        }
    }
    list->PopClipRect();

    // The weapon under the mouse.
    const Spot* touched = nullptr;
    if (hovered && aimed == Drag::None && !pointed) {
        const int x = static_cast<int>((mouse.x - origin.x) * density), y = static_cast<int>((mouse.y - origin.y) * density);
        if (x >= 0 && y >= 0 && x < image.width && y < image.height) {
            const auto id = image.id[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)];
            if (id && id != kBodyId && id <= spots.size()) touched = &spots[id - 1U];
        }
    }
    if (hovered && drag == Drag::None && (aimed != Drag::None || pointed || touched)) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    if (ImGui::IsItemActivated()) {
        grabbedCamera = camera;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            drag = Drag::Pan;
        } else if (aimed != Drag::None) {
            drag = aimed, axis = aimedAxis, tangent = aimedTangent, grabbed = selected->entry;
        } else if (const auto* picked = pointed ? pointed : touched) {
            // Picks it and starts moving it in one go.
            key = picked->entry.key, drag = Drag::Free, grabbed = picked->entry;
        } else {
            drag = Drag::Orbit;
        }
    }
    if (drag == Drag::None) return Hint();
    const auto button = drag == Drag::Pan ? ImGuiMouseButton_Right : ImGuiMouseButton_Left;
    if (ImGui::IsMouseDragging(button)) {
        if (drag != Drag::Orbit && drag != Drag::Pan) before[Id(grabbed)] = grabbed.placement;
        Pull({ mouse.x - io.MouseClickedPos[button].x, mouse.y - io.MouseClickedPos[button].y });
    }
    if (!ImGui::IsMouseDown(button)) drag = Drag::None;
    Hint();
}

void EditorPanel::Hint()
{
    w::Muted(i18n::Text("Click a weapon or its name to pick it. Drag the weapon or an arrow to move it, a ring to turn it. Drag beside the body to look around, right-drag to slide the view, scroll to zoom."));
    w::Muted(i18n::Text("Plain shapes stand in for weapons nobody nearby carries. Clothes and armor push the weapons further out on an actor."));
}

void EditorPanel::Sliders(Entry entry)
{
    auto& p = entry.placement;
    w::Muted(i18n::Format("Bone {} · from {}", p.bone, entry.plugin));
    bool changed = false;
    const auto slider = [&](const char* label, float& value, float min, float max) {
        w::Muted(i18n::Text(label));
        changed |= w::SliderFloat((std::string{ "##" } + label).c_str(), value, min, max, "%.2f");
    };
    slider("Position X", p.pos.x, -rules::kMaxPosition, rules::kMaxPosition);
    slider("Position Y", p.pos.y, -rules::kMaxPosition, rules::kMaxPosition);
    slider("Position Z", p.pos.z, -rules::kMaxPosition, rules::kMaxPosition);
    slider("Rotation X", p.rot.x, -180, 180);
    slider("Rotation Y", p.rot.y, -180, 180);
    slider("Rotation Z", p.rot.z, -180, 180);
    const auto optional = [&](const char* label, const char* sliderLabel, std::optional<float>& value, float min, float max) {
        if (w::Switch(i18n::Text(label).c_str(), value.has_value())) value = value ? std::nullopt : std::optional{ 0.0F }, changed = true;
        if (value) slider(sliderLabel, *value, min, max);
    };
    optional("Place by the weapon's length (fit)", "Fit: 0 centres it, -1 hangs it by the grip end", p.fit, -1, 1);
    optional("Rest on worn meshes", "Rest: distance off the body", p.rest, rules::kMinRest, rules::kMaxRest);
    slider("Sway (degrees)", p.swing, 0, 15);
    w::Muted(i18n::Text("Hide while"));
    for (std::size_t n = 0; n < rules::kConditionNames.size(); ++n) {
        const auto bit = 1U << n;
        if (w::Switch(i18n::Text(rules::kConditionNames[n]).c_str(), p.hideWhen & bit)) p.hideWhen ^= bit, changed = true;
    }
    if (changed) holsters::editor::Preview(entry);
    const bool dirty = holsters::editor::Dirty();
    if (w::Primary(i18n::Text("Save").c_str(), dirty)) status = holsters::editor::Save();
    ImGui::SameLine();
    if (w::Button(i18n::Text("Revert").c_str(), dirty)) holsters::editor::Revert(), before.clear(), status = i18n::Text("Reverted to the files.");
    if (!status.empty()) w::Muted(status);
}

}  // namespace b21hs::settings
