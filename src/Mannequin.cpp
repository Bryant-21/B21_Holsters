#include "Mannequin.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace b21hs::mannequin {
namespace {
using rules::Apply;
using rules::Class;
using rules::Cross;
using rules::Dot;
using rules::Mat3;
using rules::Mul;
using rules::Then;
using rules::Transposed;

constexpr float kRadians = 3.14159265358979F / 180.0F;

Vec3 Unit(Vec3 v)
{
    const float length = std::sqrt(Dot(v, v));
    return length > 1e-9F ? v * (1 / length) : Vec3{ 0, 0, 1 };
}

// Some skeletons (the behemoth's) lie on their side: their meshes are modelled upright, so the quarter turns between a
// mesh and its place on the skeleton are taken back out.
Frame Upright(const Body& body)
{
    for (const auto& shape : body.shapes) {
        for (const auto& skin : shape.skin) {
            const int bone = FindBone(body, skin.name);
            if (bone < 0) continue;
            Mat3 turn = Transposed(Mul(body.bones[static_cast<std::size_t>(bone)].world.rotate, skin.bind.rotate));
            for (auto& value : turn) value = std::round(value);
            // Not near quarter turns: the skeleton's pose differs from the mesh's here.
            const Mat3 square = Mul(turn, Transposed(turn));
            if (square == Mat3{ 1, 0, 0, 0, 1, 0, 0, 0, 1 }) return { .rotate = turn };
        }
    }
    return {};
}

void AddBox(Mesh& mesh, Vec3 low, Vec3 high)
{
    static constexpr std::array<std::array<int, 4>, 6> kFaces{ { { 0, 2, 6, 4 }, { 1, 5, 7, 3 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 }, { 0, 1, 3, 2 }, { 4, 6, 7, 5 } } };
    static constexpr std::array<Vec3, 6> kNormals{ { { -1, 0, 0 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 } } };
    for (std::size_t face = 0; face < kFaces.size(); ++face) {
        const auto base = static_cast<std::uint32_t>(mesh.points.size());
        for (const int corner : kFaces[face]) {
            mesh.points.push_back({ corner & 1 ? high.x : low.x, corner & 2 ? high.y : low.y, corner & 4 ? high.z : low.z });
            mesh.normals.push_back(kNormals[face]);
        }
        for (const std::uint32_t n : { 0U, 1U, 2U, 0U, 2U, 3U }) mesh.triangles.push_back(base + n);
    }
}

// In a weapon's own space: the grip at the origin, the length along +Y, the top +Z.
Weapon Build(Class cls)
{
    Weapon weapon;
    const auto box = [&](Vec3 low, Vec3 high) { AddBox(weapon.mesh, low, high); };
    switch (cls) {
    case Class::Pistol:
        box({ -0.7F, -3, 1 }, { 0.7F, 11, 4 });
        box({ -0.6F, -3, -5 }, { 0.6F, 0.5F, 1 });
        break;
    case Class::Rifle:
    case Class::Heavy:
        box({ -0.9F, -14, -3 }, { 0.9F, -3, 1.5F });
        box({ -1.2F, -3, -0.5F }, { 1.2F, 14, 4 });
        box({ -0.6F, -2, -5 }, { 0.6F, 1, -0.5F });
        box({ -0.7F, 5, -6 }, { 0.7F, 8, -0.5F });
        box({ -0.5F, 14, 1.2F }, { 0.5F, 34, 2.4F });
        break;
    case Class::Axe:
        box({ -0.6F, -4, -0.6F }, { 0.6F, 20, 0.6F });
        box({ -0.4F, 15, -0.6F }, { 0.4F, 21, 6 });
        break;
    case Class::Mace:
        box({ -0.6F, -4, -0.6F }, { 0.6F, 15, 0.6F });
        box({ -2.2F, 15, -2.2F }, { 2.2F, 21, 2.2F });
        break;
    case Class::TwoHand:
        box({ -0.7F, -10, -0.7F }, { 0.7F, 42, 0.7F });
        box({ -1.8F, 36, -4.5F }, { 1.8F, 42, 4.5F });
        break;
    case Class::Staff: box({ -0.7F, -30, -0.7F }, { 0.7F, 36, 0.7F }); break;
    case Class::Dagger:
        box({ -0.5F, -3, -0.6F }, { 0.5F, 2, 0.6F });
        box({ -0.2F, 2, -0.8F }, { 0.2F, 12, 0.8F });
        break;
    case Class::Bow:
        // Limbs along Y, the arrow along +X, as the bow placements expect.
        for (int n = -6; n < 6; ++n) {
            const float y = static_cast<float>(n) * 5, bend = 6 - std::abs(y + 2.5F) * std::abs(y + 2.5F) * 0.011F;
            box({ bend - 0.7F, y, -0.7F }, { bend + 0.7F, y + 5, 0.7F });
        }
        box({ -3, -29, -0.1F }, { -2.8F, 29, 0.1F });
        break;
    case Class::Shield:
        box({ -11, -9, -0.6F }, { 11, 9, 0.6F });
        box({ -8, -13, -0.6F }, { 8, -9, 0.6F });
        box({ -8, 9, -0.6F }, { 8, 13, 0.6F });
        break;
    case Class::Quiver:
        box({ -2.5F, -13, -2.5F }, { 2.5F, 11, 2.5F });
        for (const float x : { -1.4F, 1.2F })
            for (const float z : { -1.4F, 1.2F }) box({ x - 0.3F, 11, z - 0.3F }, { x + 0.3F, 17, z + 0.3F });
        break;
    case Class::Sword:
        box({ -0.6F, -5, -0.6F }, { 0.6F, 3, 0.6F });
        box({ -0.8F, 3, -3 }, { 0.8F, 4, 3 });
        box({ -0.25F, 4, -1.2F }, { 0.25F, 32, 1.2F });
        break;
    default: box({ -3, -3, -3 }, { 3, 3, 3 }); break;
    }
    Vec3 low = weapon.mesh.points.front(), high = low;
    for (const auto& p : weapon.mesh.points) {
        low = { std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z) };
        high = { std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z) };
    }
    weapon.bound.centre = (low + high) * 0.5F;
    weapon.bound.radius = std::sqrt(Dot(high - low, high - low)) / 2;
    return weapon;
}
}  // namespace

int FindBone(const Body& body, std::string_view name)
{
    const auto it = std::ranges::find(body.bones, name, &Bone::name);
    return it == body.bones.end() ? -1 : static_cast<int>(it - body.bones.begin());
}

void Pose(Body& body)
{
    const auto place = [&](const Frame& root) {
        for (auto& bone : body.bones) bone.world = Then(bone.parent < 0 ? root : body.bones[static_cast<std::size_t>(bone.parent)].world, bone.local);
    };
    place({});
    place(Upright(body));
    body.posed = {};
    for (const auto& shape : body.shapes) {
        std::vector<std::optional<Frame>> follow;
        for (const auto& skin : shape.skin) {
            const int bone = FindBone(body, skin.name);
            follow.push_back(bone < 0 ? std::nullopt : std::optional{ Then(body.bones[static_cast<std::size_t>(bone)].world, skin.bind) });
        }
        const auto base = static_cast<std::uint32_t>(body.posed.points.size());
        for (std::size_t n = 0; n < shape.points.size(); ++n) {
            Vec3 sum;
            float total = 0;
            for (std::size_t k = 0; k < 4; ++k) {
                const auto& [bone, weight] = shape.weights[n];
                if (weight[k] <= 0 || bone[k] >= follow.size() || !follow[bone[k]]) continue;
                sum = sum + Apply(*follow[bone[k]], shape.points[n]) * weight[k];
                total += weight[k];
            }
            body.posed.points.push_back(total > 0 ? sum * (1 / total) : shape.points[n]);
        }
        for (const auto index : shape.triangles) body.posed.triangles.push_back(base + index);
    }
    AddNormals(body.posed);
    if (body.posed.points.empty()) return;
    body.low = body.high = body.posed.points.front();
    for (const auto& p : body.posed.points) {
        body.low = { std::min(body.low.x, p.x), std::min(body.low.y, p.y), std::min(body.low.z, p.z) };
        body.high = { std::max(body.high.x, p.x), std::max(body.high.y, p.y), std::max(body.high.z, p.z) };
    }
}

std::vector<Vec3> RestPoints(const Body& body, std::string_view bone)
{
    std::vector<Vec3> points;
    const int self = FindBone(body, bone);
    if (self < 0) return points;
    for (const auto& shape : body.shapes) {
        // Bodies are weighted to helper bones (`_skin`) under the main ones, so a child of the bone stands in for it.
        int best = 0;
        Frame toBone;
        for (const auto& skin : shape.skin) {
            const int index = FindBone(body, skin.name);
            if (index == self) {
                best = 3;
                toBone = skin.bind;
                break;
            }
            if (index < 0 || body.bones[static_cast<std::size_t>(index)].parent != self) continue;
            const int rank = skin.name.ends_with("_skin") ? 2 : 1;
            if (rank <= best) continue;
            best = rank;
            toBone = Then(body.bones[static_cast<std::size_t>(index)].local, skin.bind);
        }
        if (!best) continue;
        for (const auto& point : shape.points) points.push_back(Apply(toBone, point));
    }
    return points;
}

void AddNormals(Mesh& mesh)
{
    const auto key = [](Vec3 p) {
        const auto part = [](float v) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::lround(v * 64)) & 0x1FFFFF); };
        return part(p.x) | part(p.y) << 21 | part(p.z) << 42;
    };
    std::unordered_map<std::uint64_t, Vec3> sums;
    for (std::size_t n = 0; n + 2 < mesh.triangles.size(); n += 3) {
        const Vec3 a = mesh.points[mesh.triangles[n]], b = mesh.points[mesh.triangles[n + 1]], c = mesh.points[mesh.triangles[n + 2]];
        const Vec3 normal = Cross(b - a, c - a);
        for (const auto& p : { a, b, c }) {
            auto& sum = sums[key(p)];
            sum = sum + normal;
        }
    }
    mesh.normals.clear();
    for (const auto& p : mesh.points) mesh.normals.push_back(Unit(sums[key(p)]));
}

const Weapon& StandIn(Class cls)
{
    static const auto shapes = [] {
        std::array<Weapon, static_cast<std::size_t>(Class::Count)> built;
        for (std::size_t n = 0; n < built.size(); ++n) built[n] = Build(static_cast<Class>(n));
        return built;
    }();
    return shapes[static_cast<std::size_t>(cls)];
}

Vec3 Camera::Toward() const
{
    return { std::sin(yaw * kRadians) * std::cos(pitch * kRadians), std::cos(yaw * kRadians) * std::cos(pitch * kRadians), std::sin(pitch * kRadians) };
}

Vec3 Camera::Right() const
{
    return { -std::cos(yaw * kRadians), std::sin(yaw * kRadians), 0 };
}

Vec3 Camera::Up() const
{
    return Cross(Toward(), Right());
}

Vec3 Camera::Seen(Vec3 offset) const
{
    return { Dot(offset, Right()) * scale, -Dot(offset, Up()) * scale, Dot(offset, Toward()) * scale };
}

void Image::Clear(int w, int h, std::uint32_t background)
{
    width = w, height = h;
    const auto size = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    colour.assign(size, background);
    depth.assign(size, std::numeric_limits<float>::lowest());
    id.assign(size, 0);
}

void Image::Draw(const Camera& camera, const Mesh& mesh, const Frame& place, Vec3 tint, std::uint8_t mark)
{
    struct Seen {
        float x, y, z, light;
    };
    const Vec3 lamp = Unit(camera.Toward() * 0.8F + camera.Up() * 0.5F - camera.Right() * 0.35F);
    const Vec3 right = camera.Right() * camera.scale, up = camera.Up() * -camera.scale, toward = camera.Toward() * camera.scale;
    std::vector<Seen> seen(mesh.points.size());
    for (std::size_t n = 0; n < seen.size(); ++n) {
        const Vec3 at = Apply(place, mesh.points[n]) - camera.centre;
        // Lit from both sides: a blade or a cloth sheet may be a single face.
        const float light = std::abs(Dot(Mul(place.rotate, mesh.normals[n]), lamp));
        seen[n] = { static_cast<float>(width) / 2 + Dot(at, right), static_cast<float>(height) / 2 + Dot(at, up), Dot(at, toward), 0.28F + 0.72F * light };
    }
    for (std::size_t n = 0; n + 2 < mesh.triangles.size(); n += 3) {
        const Seen &a = seen[mesh.triangles[n]], &b = seen[mesh.triangles[n + 1]], &c = seen[mesh.triangles[n + 2]];
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (!(std::abs(area) > 1e-6F)) continue;
        const auto [minX, maxX] = std::minmax({ a.x, b.x, c.x });
        const auto [minY, maxY] = std::minmax({ a.y, b.y, c.y });
        if (maxX < 0 || maxY < 0 || minX > static_cast<float>(width) || minY > static_cast<float>(height)) continue;
        const int x0 = std::max(0, static_cast<int>(minX)), x1 = static_cast<int>(std::min(static_cast<float>(width - 1), maxX));
        const int y0 = std::max(0, static_cast<int>(minY)), y1 = static_cast<int>(std::min(static_cast<float>(height - 1), maxY));
        for (int y = y0; y <= y1; ++y) {
            const float py = static_cast<float>(y) + 0.5F;
            for (int x = x0; x <= x1; ++x) {
                const float px = static_cast<float>(x) + 0.5F;
                const float v = ((px - a.x) * (c.y - a.y) - (py - a.y) * (c.x - a.x)) / area;
                const float w = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / area;
                const float u = 1 - v - w;
                if (u < 0 || v < 0 || w < 0) continue;
                const auto at = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
                const float z = u * a.z + v * b.z + w * c.z;
                if (z <= depth[at]) continue;
                const float light = u * a.light + v * b.light + w * c.light;
                const auto byte = [&](float part) { return static_cast<std::uint32_t>(std::clamp(part * light, 0.0F, 1.0F) * 255.0F); };
                depth[at] = z;
                id[at] = mark;
                colour[at] = 0xFF000000U | byte(tint.z) << 16 | byte(tint.y) << 8 | byte(tint.x);
            }
        }
    }
}

std::vector<std::uint32_t> Image::Halved() const
{
    const int w = width / 2, h = height / 2;
    std::vector<std::uint32_t> half(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto* top = &colour[static_cast<std::size_t>(y) * 2 * static_cast<std::size_t>(width) + static_cast<std::size_t>(x) * 2];
            std::uint32_t sum = 0;
            for (const int shift : { 0, 8, 16, 24 }) {
                std::uint32_t part = 2;
                for (const auto pixel : { top[0], top[1], top[width], top[width + 1] }) part += pixel >> shift & 0xFF;
                sum |= part / 4 << shift;
            }
            half[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = sum;
        }
    return half;
}

}  // namespace b21hs::mannequin
