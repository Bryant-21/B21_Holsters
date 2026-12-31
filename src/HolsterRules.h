#pragma once
// Engine-free holster rules: weapon classes, slots, visibility, resting on worn meshes and the placement catalog.
// Tested by tests/test_rules.cpp.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

namespace b21hs::rules {

enum class Class : std::uint8_t { None, Pistol, Rifle, Heavy, Sword, Dagger, Axe, Mace, TwoHand, Bow, Staff, Shield, Quiver, Count };
// BackPair is a placement only: where the BackA weapon sits while BackB is in use too.
enum class Slot : std::uint8_t { BackA, BackB, ThighR, ThighL, HipL, HipR, Knife, Quiver, ShieldBack, BackPair, Count };

inline constexpr auto kSlots = static_cast<std::size_t>(Slot::Count);
inline constexpr std::array<std::string_view, kSlots> kSlotNames{
    "BackA", "BackB", "ThighR", "ThighL", "HipL", "HipR", "Knife", "Quiver", "ShieldBack", "BackPair" };
inline constexpr std::array<std::string_view, static_cast<std::size_t>(Class::Count)> kClassNames{
    "None", "Pistol", "Rifle", "Heavy", "Sword", "Dagger", "Axe", "Mace", "TwoHand", "Bow", "Staff", "Shield", "Quiver" };

constexpr std::string_view Name(Slot slot) { return kSlotNames[static_cast<std::size_t>(slot)]; }
constexpr std::string_view Name(Class cls) { return kClassNames[static_cast<std::size_t>(cls)]; }

template <class E, std::size_t N>
constexpr std::optional<E> Named(const std::array<std::string_view, N>& names, std::string_view name)
{
    for (std::size_t n = 0; n < N; ++n)
        if (names[n] == name) return static_cast<E>(n);
    return std::nullopt;
}

// `weaponType` is RE::WEAPON_TYPE's ordinal. Fists, grenades and mines have no holster.
constexpr Class Classify(std::uint8_t weaponType, bool pistol, bool heavy)
{
    switch (weaponType) {
    case 1: return Class::Sword;
    case 2: return Class::Dagger;
    case 3: return Class::Axe;
    case 4: return Class::Mace;
    case 5:
    case 6: return Class::TwoHand;
    case 7: return Class::Bow;
    case 8: return Class::Staff;
    case 9: return heavy ? Class::Heavy : pistol ? Class::Pistol : Class::Rifle;
    default: return Class::None;
    }
}

// Which weapon classes show at all; a class turned off takes no slot.
struct Classes {
    bool pistols{ true }, rifles{ true }, heavy{}, oneHand{ true }, twoHand{ true }, knives{ true }, bows{ true };
};

constexpr bool Allowed(Class cls, const Classes& on)
{
    switch (cls) {
    case Class::Pistol: return on.pistols;
    case Class::Rifle: return on.rifles;
    case Class::Heavy: return on.heavy;
    case Class::Sword:
    case Class::Axe:
    case Class::Mace: return on.oneHand;
    case Class::TwoHand:
    case Class::Staff: return on.twoHand;
    case Class::Dagger: return on.knives;
    case Class::Bow: return on.bows;
    default: return true;
    }
}

// `lifeState` is RE::ACTOR_LIFE_STATE's ordinal: dying or dead. Bleeding out and essential down count as alive.
constexpr bool Dead(std::uint32_t lifeState) { return lifeState == 1 || lifeState == 2; }

// A favorited stack that rides in a belt pouch: aid (ALCH) with `aid`, any other item but a weapon or a worn one with `other`.
constexpr bool Pouched(bool weapon, bool alchemy, bool worn, bool aid, bool other)
{
    return !weapon && !worn && (alchemy ? aid : other);
}

struct SlotPair {
    Slot first{ Slot::Count }, second{ Slot::Count };
};

constexpr SlotPair Preferred(Class cls)
{
    switch (cls) {
    case Class::Pistol: return { Slot::ThighR, Slot::ThighL };
    case Class::Rifle:
    case Class::Heavy:
    case Class::TwoHand:
    case Class::Bow:
    case Class::Staff: return { Slot::BackA, Slot::BackB };
    case Class::Sword:
    case Class::Axe:
    case Class::Mace: return { Slot::HipL, Slot::HipR };
    case Class::Dagger: return { Slot::Knife, Slot::Count };
    case Class::Shield: return { Slot::ShieldBack, Slot::Count };
    case Class::Quiver: return { Slot::Quiver, Slot::Count };
    default: return {};
    }
}

struct Wanted {
    Class cls{ Class::None };
    bool leftHand{};
    bool held{};  // in the hand: a stored item never takes its holster
};

namespace detail {
inline std::vector<Slot> AssignInOrder(std::span<const Wanted> items, const std::vector<bool>& skipped)
{
    std::array<bool, kSlots> taken{};
    std::vector<Slot> slots;
    slots.reserve(items.size());
    for (std::size_t n = 0; n < items.size(); ++n) {
        const auto& item = items[n];
        auto [first, second] = skipped[n] ? SlotPair{} : Preferred(item.cls);
        if (item.leftHand && second != Slot::Count) std::swap(first, second);
        auto pick = Slot::Count;
        for (const auto slot : { first, second }) {
            if (slot == Slot::Count || taken[static_cast<std::size_t>(slot)]) continue;
            taken[static_cast<std::size_t>(pick = slot)] = true;
            break;
        }
        slots.push_back(pick);
    }
    return slots;
}
}  // namespace detail

// One favorite can be several stacks: the Pip-Boy puts the quick key on every stack behind a row, and when one of two
// guns alike gets another condition or mod, both keep it. `weapon` is the form, `key` the quick key or -1.
struct Favorite {
    const void* weapon{};
    int key{ -1 };
    bool held{};
};

// Whether another entry already shows the favorite: the one in the hand, else the first stack.
inline bool ShownElsewhere(std::span<const Favorite> all, std::size_t n)
{
    if (all[n].held || all[n].key < 0) return false;
    for (std::size_t m = 0; m < all.size(); ++m)
        if (m != n && all[m].weapon == all[n].weapon && all[m].key == all[n].key && (all[m].held || m < n)) return true;
    return false;
}

// One slot per item, Slot::Count when none is free. Earlier items win (equipped before favorites), except that a held
// item keeps a holster: the last stored item on one of its slots gives way. A left-hand item starts at its class's
// second slot, so two pistols sit on both thighs.
inline std::vector<Slot> Assign(std::span<const Wanted> items)
{
    std::vector<bool> skipped(items.size());
    for (;;) {
        auto slots = detail::AssignInOrder(items, skipped);
        std::size_t lost = 0;
        while (lost < items.size() && !(items[lost].held && slots[lost] == Slot::Count && Preferred(items[lost].cls).first != Slot::Count)) ++lost;
        if (lost == items.size()) return slots;
        const auto [first, second] = Preferred(items[lost].cls);
        auto yield = items.size();
        for (std::size_t n = items.size(); n-- > 0;)
            if (!items[n].held && (slots[n] == first || slots[n] == second)) {
                yield = n;
                break;
            }
        if (yield == items.size()) return slots;
        skipped[yield] = true;
    }
}

// `weaponState` is RE::WEAPON_STATE's ordinal (0 sheathed, 3 drawn). With a weapon in the hand the copy follows the
// engine's hand-bone cull, so it swaps on the same weaponDraw / weaponSheathe event; an animation cull while drawn
// (stimpak, Pip-Boy) shows nothing.
constexpr bool Holstered(std::uint8_t weaponState, bool handWeapon, bool handBoneCulled)
{
    return handWeapon ? handBoneCulled && weaponState != 3 : weaponState == 0;
}

struct Vec3 {
    float x{}, y{}, z{};
    bool operator==(const Vec3&) const = default;
};

constexpr Vec3 operator+(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
constexpr Vec3 operator*(Vec3 v, float scale) { return { v.x * scale, v.y * scale, v.z * scale }; }
constexpr float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 Cross(Vec3 a, Vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

struct Sphere {
    Vec3 centre;
    float radius{};
};

// The smallest sphere holding both.
inline Sphere Merge(const Sphere& a, const Sphere& b)
{
    const Vec3 d = b.centre - a.centre;
    const float distance = std::sqrt(Dot(d, d));
    if (distance + b.radius <= a.radius) return a;
    if (distance + a.radius <= b.radius) return b;
    const float radius = (distance + a.radius + b.radius) / 2;
    return { a.centre + d * ((radius - a.radius) / distance), radius };
}

struct Part {
    Sphere sphere;
    bool effect{};  // drawn by the effect shader: sight dots, glass, glows
};

// The player's reflex sights draw their dot some 60 units ahead of the gun, so effects count only when nothing else does.
inline std::optional<Sphere> Bound(std::span<const Part> parts)
{
    const bool solid = std::ranges::any_of(parts, [](const Part& part) { return !part.effect; });
    std::optional<Sphere> bound;
    for (const auto& part : parts)
        if (!solid || !part.effect) bound = bound ? Merge(*bound, part.sphere) : part.sphere;
    return bound;
}

// What the actor is doing, as bits: a placement, weapon or actor rule with `hideWhen` hides its copy while any is set.
// `unarmored`: nothing worn on the body or as torso armor, and not in power armor. `settlement`: in a workshop settlement.
enum Condition : std::uint32_t {
    kCombat = 1, kSneaking = 2, kSwimming = 4, kSitting = 8, kSleeping = 16, kInterior = 32, kUnarmored = 64, kSettlement = 128 };
inline constexpr std::array<std::string_view, 8> kConditionNames{
    "combat", "sneaking", "swimming", "sitting", "sleeping", "interior", "unarmored", "settlement" };

// `sitSleep` is RE::SIT_SLEEP_STATE's ordinal: getting in (1-3, 5-7) counts, getting up (4, 8) does not.
constexpr std::uint32_t Conditions(bool combat, bool sneaking, bool swimming, std::int32_t sitSleep, bool interior, bool unarmored, bool settlement)
{
    return (combat ? kCombat : 0) | (sneaking ? kSneaking : 0) | (swimming ? kSwimming : 0) |
           (sitSleep >= 1 && sitSleep <= 3 ? kSitting : 0) | (sitSleep >= 5 && sitSleep <= 7 ? kSleeping : 0) | (interior ? kInterior : 0) |
           (unarmored ? kUnarmored : 0) | (settlement ? kSettlement : 0);
}

struct Placement {
    std::string bone;
    std::uint32_t hideWhen{};
    Vec3 pos;  // parent bone space
    Vec3 rot;  // Euler XYZ, degrees
    Vec3 out;  // unit, parent bone space: away from the body
    // Unset: the weapon's origin (its grip) sits at `pos`. Set: the point of the weapon's bound at
    // centre + fit * radius along its length (+Y) does, so weapons of any length sit centred (0) or hang by one end.
    std::optional<float> fit;
    // Set: the weapon moves along `out` until its centre is this far off the worn meshes under it; `pos` is where it
    // sits when nothing worn follows the bone.
    std::optional<float> rest;
    float reach{ 3.0F };  // half the width of the strip of body it rests on
    // Worn points further out than this are not what the weapon rests on: an arm or a hand beside a thigh. The back
    // slots set it deep enough for a backpack.
    float limit{ 12.0F };
    float swing{};  // degrees the weapon may sway on its strap while the actor moves; 0 holds it still
    // Degrees a resting weapon may tip to follow the body under it. A back curves away from a straight gun, which
    // touches it at the shoulder blades only and hovers from there down.
    float lean{};
    bool operator==(const Placement&) const = default;
};

// The strip of body under a weapon, in the placement bone's space.
struct Footprint {
    Vec3 centre, along, out;  // `along` and `out` are unit
    float half{};             // half the weapon's length
    float reach{};            // half the strip's width
    float limit{};            // nothing further out than this is body under the weapon (an arm, a hand)
};

// Raises `surface` to `point`'s height above the footprint's centre along `out` when the point lies under the strip.
constexpr void Rest(const Footprint& footprint, Vec3 point, std::optional<float>& surface)
{
    const Vec3 d = point - footprint.centre;
    const float height = Dot(d, footprint.out);
    if (height > footprint.limit || (surface && height <= *surface)) return;
    const Vec3 flat = d - footprint.out * height;
    const Vec3 off = flat - footprint.along * std::clamp(Dot(flat, footprint.along), -footprint.half, footprint.half);
    if (Dot(off, off) <= footprint.reach * footprint.reach) surface = height;
}

struct Rig {
    std::string name;
    std::string marker;  // the rig fits a skeleton that has this node
    std::unordered_map<std::string, Placement> placements;  // "Slot" or "Slot.Class"
};

struct Adjust {
    bool hide{};
    std::uint32_t hideWhen{};  // Condition bits
    Vec3 pos, rot;             // extra offset in the slot's space
    float lift{};              // added to the placement's `rest`: half the thickness of a model that hangs flat
};

// How a model made to lie or stand on the ground hangs at a belt place (+Y up, +Z away from the body): what is tallest
// stands upright, anything else lies flat with the side seen from above facing out. All zero (no bounds): as modelled.
constexpr Adjust Hang(Vec3 size)
{
    if (size.y >= size.x && size.y >= size.z) return { .lift = size.z / 2 };
    if (size.z >= size.x || size.z > size.y) return { .rot = { 90, 0, 180 }, .lift = size.y / 2 };
    return { .rot = { 0, 0, -90 }, .lift = size.z / 2 };
}

struct WeaponRule : Adjust {
    Class cls{ Class::None };  // None: classify as usual
};

// One NPC's or one race's holsters: the whole actor, or per slot.
struct ActorRule : Adjust {
    std::unordered_map<Slot, Adjust> slots;
};

// Any item with a model, shown at a rig's "Item.<place>" placement while it is carried (not worn).
struct ItemRule {
    std::string place;
    std::uint32_t count{ 1 };          // carried at least this many
    std::uint32_t hideWhen{};
    bool always{};                     // shown without being carried: a static, a prop
    std::vector<std::string> actors;   // lower-case "XXXXXX:plugin" NPCs or races; empty: everyone
};

struct Catalog {
    std::vector<Rig> rigs;                                // first whose marker exists wins
    std::unordered_map<std::string, WeaponRule> weapons;  // lower-case "XXXXXX:plugin" or "kw:editorid"
    std::unordered_map<std::string, ActorRule> actors;    // lower-case "XXXXXX:plugin": an NPC or a race
    // Lower-case "XXXXXX:plugin" or "kw:editorid", in priority order: plugin load order, then key order in a file.
    std::vector<std::pair<std::string, ItemRule>> items;
};

inline constexpr std::string_view kItemPrefix = "Item.";

inline const Placement* FindItem(const Rig& rig, std::string_view place)
{
    const auto it = rig.placements.find(std::string{ kItemPrefix } + std::string{ place });
    return it != rig.placements.end() ? &it->second : nullptr;
}

using Mat3 = std::array<float, 9>;  // row-major, v' = M v

constexpr Mat3 Mul(const Mat3& a, const Mat3& b)
{
    Mat3 m{};
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c)
            for (std::size_t k = 0; k < 3; ++k) m[r * 3 + c] += a[r * 3 + k] * b[k * 3 + c];
    return m;
}

constexpr Vec3 Mul(const Mat3& m, Vec3 v)
{
    return { m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z, m[6] * v.x + m[7] * v.y + m[8] * v.z };
}

// Euler degrees, applied X, then Y, then Z, about the parent's axes.
inline Mat3 Rotation(Vec3 degrees)
{
    constexpr float kRadians = 3.14159265358979F / 180.0F;
    const float cx = std::cos(degrees.x * kRadians), sx = std::sin(degrees.x * kRadians);
    const float cy = std::cos(degrees.y * kRadians), sy = std::sin(degrees.y * kRadians);
    const float cz = std::cos(degrees.z * kRadians), sz = std::sin(degrees.z * kRadians);
    const Mat3 x{ 1, 0, 0, 0, cx, -sx, 0, sx, cx };
    const Mat3 y{ cy, 0, sy, 0, 1, 0, -sy, 0, cy };
    const Mat3 z{ cz, -sz, 0, sz, cz, 0, 0, 0, 1 };
    return Mul(z, Mul(y, x));
}

struct Local {
    Mat3 rotate{};
    Vec3 translate;
    Vec3 along;  // unit: the weapon's length
    float lift{};
};

// The slot's placement, then the actor's offset for the slot, then the weapon's own, each in the space before it.
// `bound` is the weapon's bound in its own space.
inline Local Compose(const Placement& placement, const Adjust* rule, const Sphere& bound, const Adjust* actor = nullptr)
{
    Local local{ Rotation(placement.rot), placement.pos };
    const auto apply = [&](const Adjust* adjust) {
        if (!adjust) return;
        local.translate = local.translate + Mul(local.rotate, adjust->pos);
        local.rotate = Mul(local.rotate, Rotation(adjust->rot));
    };
    apply(actor);
    // The weapon's own turn lines up a model whose length is not its +Y (some bows): the length stays the slot's +Y.
    local.along = Mul(local.rotate, Vec3{ 0, 1, 0 });
    apply(rule);
    if (rule) local.lift = rule->lift;
    if (placement.fit) local.translate = local.translate - Mul(local.rotate, bound.centre) - local.along * (*placement.fit * bound.radius);
    return local;
}

inline Mat3 Turn(Vec3 v);

// Moves a composed weapon along `out` onto the body under it. `points(visit)` calls `visit` with every body point in the
// placement bone's space. Returns the height it rests on; without `rest`, or with nothing under it, the weapon stays.
// With `lean` it also tips toward the body until a second point holds it, unless the placement tips it already.
template <class Points>
std::optional<float> Settle(const Placement& placement, const Sphere& weapon, Local& local, Points&& points)
{
    if (!placement.rest) return std::nullopt;
    // The strip runs the weapon's whole length, so an end rests on what sticks out there (a bedroll under a pack).
    const Footprint footprint{ .centre = local.translate + Mul(local.rotate, weapon.centre), .along = local.along, .out = placement.out,
        .half = weapon.radius, .reach = placement.reach, .limit = placement.limit };
    // The highest body point under each stretch of the weapon's length.
    std::array<std::optional<float>, 32> stretches;
    constexpr auto kLast = static_cast<float>(stretches.size() - 1);
    const auto at = [&](std::size_t n) { return footprint.half * (2 * static_cast<float>(n) / kLast - 1); };
    points([&](Vec3 point) {
        const float along = footprint.half > 0 ? Dot(point - footprint.centre, footprint.along) / footprint.half : 0;
        Rest(footprint, point, stretches[static_cast<std::size_t>(std::lround((std::clamp(along, -1.0F, 1.0F) + 1) / 2 * kLast))]);
    });
    float middle = 0, covered = 0;
    for (std::size_t n = 0; n < stretches.size(); ++n)
        if (stretches[n]) middle += at(n), ++covered;
    if (!covered) return std::nullopt;
    middle /= covered;
    // How high the weapon's line must lie at `where` to clear every stretch when it rises by `slope` toward the tip.
    const auto height = [&](float slope, float where) {
        float top = -std::numeric_limits<float>::max();
        for (std::size_t n = 0; n < stretches.size(); ++n)
            if (stretches[n]) top = std::max(top, *stretches[n] - slope * (at(n) - where));
        return top;
    };
    constexpr float kRadians = 3.14159265358979F / 180.0F;
    float tip = 0;
    if (std::abs(Dot(local.along, placement.out)) < 0.01F) {
        // Lowest over the middle of the body it covers is the least gap along the whole weapon.
        float lowest = height(0, middle);
        for (float degrees = 0.5F; degrees <= placement.lean; degrees += 0.5F)
            for (const float angle : { degrees * kRadians, -degrees * kRadians })
                if (const float top = height(std::tan(angle), middle); top < lowest - 1e-3F) lowest = top, tip = angle;
    }
    const float surface = height(std::tan(tip), 0);
    if (tip != 0) {
        const auto turn = Turn(Cross(local.along, placement.out) * tip);
        local.rotate = Mul(turn, local.rotate);
        local.along = Mul(turn, local.along);
        local.translate = footprint.centre - Mul(local.rotate, weapon.centre);
    }
    local.translate = local.translate + placement.out * (surface + *placement.rest + local.lift);
    return surface;
}

// Maps a point into the parent space: translate + rotate * (point * scale).
struct Frame {
    Mat3 rotate{ 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    Vec3 translate;
    float scale{ 1.0F };
    bool operator==(const Frame&) const = default;
};

constexpr Vec3 Apply(const Frame& frame, Vec3 point)
{
    return frame.translate + Mul(frame.rotate, point * frame.scale);
}

constexpr Frame Then(const Frame& outer, const Frame& inner)
{
    return { Mul(outer.rotate, inner.rotate), Apply(outer, inner.translate), outer.scale * inner.scale };
}

constexpr Mat3 Transposed(const Mat3& m)
{
    return { m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8] };
}

// A world-space offset in the space of `bone`.
constexpr Vec3 IntoBone(const Frame& bone, Vec3 offset)
{
    return Mul(Transposed(bone.rotate), offset) * (1 / bone.scale);
}

// What the editor's sliders reach; a drag stops there too.
inline constexpr float kMaxPosition = 60.0F, kMinRest = -5.0F, kMaxRest = 10.0F;

// A drag by `delta` (bone space). On a weapon resting on the body, moving away from the body is a change of `rest`:
// the body under it decides the rest of that distance, so `pos` along `out` would do nothing.
inline Placement Moved(Placement placement, Vec3 delta, bool resting)
{
    if (resting && placement.rest) {
        const float away = Dot(delta, placement.out);
        placement.rest = std::clamp(*placement.rest + away, kMinRest, kMaxRest);
        delta = delta - placement.out * away;
    }
    const auto add = [](float& value, float by) { value = std::clamp(value + by, -kMaxPosition, kMaxPosition); };
    add(placement.pos.x, delta.x);
    add(placement.pos.y, delta.y);
    add(placement.pos.z, delta.z);
    return placement;
}

// The rotation a rotation vector stands for (axis times angle in radians).
inline Mat3 Turn(Vec3 v)
{
    const float angle = std::sqrt(Dot(v, v));
    if (angle < 1e-6F) return { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    const Vec3 k = v * (1 / angle);
    const float c = std::cos(angle), s = std::sin(angle), t = 1 - c;
    return { t * k.x * k.x + c, t * k.x * k.y - s * k.z, t * k.x * k.z + s * k.y,
        t * k.x * k.y + s * k.z, t * k.y * k.y + c, t * k.y * k.z - s * k.x,
        t * k.x * k.z - s * k.y, t * k.y * k.z + s * k.x, t * k.z * k.z + c };
}

// The degrees Rotation() makes `m` from. Pointing straight up or down (Y at 90) X and Z turn the same way: X takes it all.
inline Vec3 Degrees(const Mat3& m)
{
    constexpr float kDegrees = 180.0F / 3.14159265358979F;
    const float sy = std::clamp(-m[6], -1.0F, 1.0F);
    const bool locked = std::abs(sy) > 0.99999F;
    const float x = locked ? std::atan2(sy * m[1], m[4]) : std::atan2(m[7], m[8]);
    const float z = locked ? 0.0F : std::atan2(m[3], m[0]);
    return Vec3{ x, std::asin(sy), z } * kDegrees;
}

// A drag that turns the weapon by `radians` about `axis` (unit, bone space).
inline Placement Turned(Placement placement, Vec3 axis, float radians)
{
    placement.rot = Degrees(Mul(Turn(axis * radians), Rotation(placement.rot)));
    return placement;
}

// How a holstered weapon hangs on its strap, in the placement bone's space.
struct Strap {
    Vec3 arm;        // from the hang point to the weapon's centre
    Vec3 out;        // unit, away from the body; zero: it hangs free
    float max{};     // radians
};

// The weapon's sway: a small rotation about the hang point (a rotation vector, radians) and its rate.
struct Sway {
    Vec3 angle, speed;
};

inline constexpr float kSwayHz = 2.8F;        // a strapped weapon's own bounce
inline constexpr float kSwayDamping = 0.3F;   // of critical: it settles in about half a second

// Advances the sway by `dt` seconds while the bone, at the weapon's centre, accelerates by `accel` (bone space).
inline void Step(Sway& sway, const Strap& strap, Vec3 accel, float dt)
{
    const float reach2 = Dot(strap.arm, strap.arm);
    if (reach2 < 1 || strap.max <= 0) return sway = {}, void();
    constexpr float w = 2 * 3.14159265358979F * kSwayHz;
    // Seen from the bone, the weapon is pushed against the acceleration.
    const Vec3 push = Cross(strap.arm, accel) * (-1 / reach2);
    sway.speed = sway.speed + (push - sway.angle * (w * w) - sway.speed * (2 * kSwayDamping * w)) * dt;
    // A spin about the weapon's own length shows nothing and nothing pulls it back.
    const Vec3 along = strap.arm * (1 / std::sqrt(reach2));
    sway.speed = sway.speed - along * Dot(sway.speed, along);
    sway.angle = sway.angle + sway.speed * dt;
    sway.angle = sway.angle - along * Dot(sway.angle, along);
    // A weapon lying on the body swings along it, never into it or off it: a turn about `lean` would.
    Vec3 lean = Cross(strap.arm, strap.out);
    if (const float length = std::sqrt(Dot(lean, lean)); length > 1e-3F) {
        lean = lean * (1 / length);
        sway.angle = sway.angle - lean * Dot(sway.angle, lean);
        sway.speed = sway.speed - lean * Dot(sway.speed, lean);
    }
    // Only a runaway is stopped here; Eased shows the angle easing into the limit.
    if (const float angle = std::sqrt(Dot(sway.angle, sway.angle)); angle > 2 * strap.max) {
        const Vec3 unit = sway.angle * (1 / angle);
        sway.angle = unit * (2 * strap.max);
        sway.speed = sway.speed - unit * std::max(0.0F, Dot(sway.speed, unit));
    }
}

// Below this (units per second) the actor stands. Standing, its bones still move with the idle animation, and a
// position differenced twice turns that and frame-to-frame noise into kicks that keep the spring bouncing.
inline constexpr float kStillSpeed = 20.0F;

// Whether the bone's acceleration between two of the actor's world speeds pushes the sway: either end moving does,
// so a stop or a landing still swings the weapon.
constexpr bool Travelling(Vec3 before, Vec3 after)
{
    return std::max(Dot(before, before), Dot(after, after)) > kStillSpeed * kStillSpeed;
}

// The turn to show: the sway's angle eased into the limit, so it never stops dead.
inline Vec3 Eased(const Sway& sway, float max)
{
    const float angle = std::sqrt(Dot(sway.angle, sway.angle));
    return angle < 1e-6F || max <= 0 ? Vec3{} : sway.angle * (max * std::tanh(angle / max) / angle);
}

// A belt item hung by its top: the world position and velocity of its centre.
struct Pendulum {
    Vec3 at, speed;
};

inline constexpr float kGravity = 686.0F;     // units/s2, 70 units to the metre
inline constexpr float kHangDamping = 2.5F;   // per second

// Advances a centre hung `length` below `hook` by `dt` seconds. It stops against the body, whose surface faces `out`
// (unit, or zero: nothing in the way).
inline void Step(Pendulum& hung, Vec3 hook, Vec3 out, float length, float dt)
{
    const Vec3 speed = (hung.speed - Vec3{ 0, 0, kGravity * dt }) * std::exp(-kHangDamping * dt);
    Vec3 arm = hung.at + speed * dt - hook;
    arm = arm - out * std::min(0.0F, Dot(arm, out));
    const float reach = std::sqrt(Dot(arm, arm));
    if (reach < 1e-3F) return;
    const Vec3 next = hook + arm * (length / reach);
    hung = { .at = next, .speed = (next - hung.at) * (1 / dt) };
}

// The shortest turn from one direction to another, as a rotation vector.
inline Vec3 Between(Vec3 from, Vec3 to)
{
    const Vec3 axis = Cross(from, to);
    const float size = std::sqrt(Dot(axis, axis));
    return size < 1e-6F ? Vec3{} : axis * (std::atan2(size, Dot(from, to)) / size);
}

// The holster a placement key is for ("BackA.Bow"): Slot::Count for an item's ("Item.<place>").
inline Slot SlotOf(std::string_view key)
{
    return Named<Slot>(kSlotNames, key.substr(0, key.find('.'))).value_or(Slot::Count);
}

// What a placement key carries: its own class, else the one its slot is first for.
inline Class ClassOf(std::string_view key)
{
    const auto slot = SlotOf(key);
    if (slot == Slot::Count) return Class::None;
    if (const auto dot = key.find('.'); dot != std::string_view::npos) return Named<Class>(kClassNames, key.substr(dot + 1)).value_or(Class::None);
    switch (slot) {
    case Slot::ThighR:
    case Slot::ThighL: return Class::Pistol;
    case Slot::HipL:
    case Slot::HipR: return Class::Sword;
    case Slot::Knife: return Class::Dagger;
    case Slot::Quiver: return Class::Quiver;
    case Slot::ShieldBack: return Class::Shield;
    default: return Class::Rifle;
    }
}

// The editor shows one weapon per holster: the selected placement in its own, the plain one in the others.
inline bool Staged(std::string_view key, std::string_view selected)
{
    if (key == selected) return true;
    const auto holster = [](std::string_view of) { const auto slot = SlotOf(of); return slot == Slot::BackPair ? Slot::BackA : slot; };
    if (holster(key) == Slot::Count) return true;
    return holster(key) != holster(selected) && SlotOf(key) != Slot::BackPair && key.find('.') == std::string_view::npos;
}

inline std::string Lower(std::string_view text)
{
    std::string lower{ text };
    std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

inline const Placement* Find(const Rig& rig, Slot slot, Class cls, bool paired = false)
{
    if (paired && slot == Slot::BackA)
        if (const auto* pair = Find(rig, Slot::BackPair, cls)) return pair;
    const std::string base{ Name(slot) };
    if (const auto it = rig.placements.find(base + "." + std::string{ Name(cls) }); it != rig.placements.end()) return &it->second;
    const auto it = rig.placements.find(base);
    return it != rig.placements.end() ? &it->second : nullptr;
}

namespace detail {
inline bool Read(const nlohmann::json& json, const char* key, Vec3& value)
{
    const auto it = json.find(key);
    if (it == json.end()) return true;
    if (!it->is_array() || it->size() != 3 || !std::ranges::all_of(*it, [](const auto& n) { return n.is_number(); })) return false;
    value = { (*it)[0].template get<float>(), (*it)[1].template get<float>(), (*it)[2].template get<float>() };
    return true;
}

// "hideWhen": ["combat", "sitting"] -> Condition bits.
inline bool ReadConditions(const nlohmann::json& json, std::uint32_t& bits)
{
    const auto it = json.find("hideWhen");
    if (it == json.end()) return true;
    if (!it->is_array()) return false;
    for (const auto& name : *it) {
        const auto index = name.is_string() ? Named<std::size_t>(kConditionNames, name.template get<std::string>()) : std::nullopt;
        if (!index) return false;
        bits |= 1U << *index;
    }
    return true;
}

inline bool Read(const nlohmann::json& json, Adjust& adjust)
{
    if (!json.is_object() || !Read(json, "pos", adjust.pos) || !Read(json, "rot", adjust.rot) || !ReadConditions(json, adjust.hideWhen)) return false;
    const auto hide = json.find("hide");
    if (hide == json.end()) return true;
    if (!hide->is_boolean()) return false;
    adjust.hide = hide->template get<bool>();
    return true;
}
}

// Adds one catalog file. Later files replace rigs' placements and weapons key by key. A bad row is
// skipped and reported in `problems`; nothing throws.
inline void Merge(Catalog& catalog, const nlohmann::json& document, std::vector<std::string>& problems)
{
    if (!document.is_object()) return problems.emplace_back("not an object"), void();
    if (const auto rigs = document.find("rigs"); rigs != document.end() && rigs->is_array()) {
        for (const auto& row : *rigs) {
            if (!row.is_object() || !row.value("name", nlohmann::json{}).is_string() || !row.value("marker", nlohmann::json{}).is_string()) {
                problems.emplace_back("rig without name or marker");
                continue;
            }
            const auto name = row["name"].template get<std::string>();
            auto it = std::ranges::find(catalog.rigs, name, &Rig::name);
            if (it == catalog.rigs.end()) it = catalog.rigs.insert(catalog.rigs.end(), Rig{ .name = name });
            it->marker = row["marker"].template get<std::string>();
            const auto placements = row.find("placements");
            if (placements == row.end() || !placements->is_object()) continue;
            for (const auto& [key, value] : placements->items()) {
                const auto slot = Named<Slot>(kSlotNames, std::string_view{ key }.substr(0, key.find('.')));
                const auto dot = key.find('.');
                const bool classOk = dot == std::string::npos || Named<Class>(kClassNames, std::string_view{ key }.substr(dot + 1));
                const bool item = key.starts_with(kItemPrefix) && key.size() > kItemPrefix.size();
                Placement placement;
                if (!(item || (slot && classOk)) || !value.is_object() || !value.value("bone", nlohmann::json{}).is_string() ||
                    !detail::Read(value, "pos", placement.pos) || !detail::Read(value, "rot", placement.rot) ||
                    !detail::Read(value, "out", placement.out) || !detail::ReadConditions(value, placement.hideWhen) ||
                    !value.value("fit", nlohmann::json(0)).is_number() ||
                    !value.value("rest", nlohmann::json(0)).is_number()) {
                    problems.emplace_back("rig " + name + ": bad placement " + key);
                    continue;
                }
                if (const auto fit = value.find("fit"); fit != value.end()) placement.fit = fit->template get<float>();
                if (const auto rest = value.find("rest"); rest != value.end()) placement.rest = rest->template get<float>();
                if (const auto reach = value.find("reach"); reach != value.end() && reach->is_number()) placement.reach = reach->template get<float>();
                if (const auto limit = value.find("limit"); limit != value.end() && limit->is_number()) placement.limit = limit->template get<float>();
                if (const auto swing = value.find("swing"); swing != value.end() && swing->is_number()) placement.swing = swing->template get<float>();
                if (const auto lean = value.find("lean"); lean != value.end() && lean->is_number()) placement.lean = lean->template get<float>();
                if (const float length = std::sqrt(Dot(placement.out, placement.out)); length > 0) placement.out = placement.out * (1 / length);
                placement.bone = value["bone"].template get<std::string>();
                it->placements[key] = std::move(placement);
            }
        }
    }
    if (const auto weapons = document.find("weapons"); weapons != document.end() && weapons->is_object()) {
        for (const auto& [form, value] : weapons->items()) {
            WeaponRule rule;
            bool ok = detail::Read(value, rule);
            if (ok) {
                if (const auto cls = value.find("class"); cls != value.end()) {
                    const auto named = cls->is_string() ? Named<Class>(kClassNames, cls->template get<std::string>()) : std::nullopt;
                    if ((ok = named.has_value())) rule.cls = *named;
                }
            }
            if (ok) catalog.weapons[Lower(form)] = rule;
            else problems.emplace_back("bad weapon " + form);
        }
    }
    if (const auto actors = document.find("actors"); actors != document.end() && actors->is_object()) {
        for (const auto& [form, value] : actors->items()) {
            ActorRule rule;
            bool ok = detail::Read(value, rule);
            if (const auto slots = ok ? value.find("slots") : value.end(); slots != value.end() && (ok = slots->is_object())) {
                for (const auto& [key, entry] : slots->items()) {
                    const auto slot = Named<Slot>(kSlotNames, key);
                    if (!slot || !detail::Read(entry, rule.slots[*slot])) ok = false;
                }
            }
            if (ok) catalog.actors[Lower(form)] = std::move(rule);
            else problems.emplace_back("bad actor " + form);
        }
    }
    if (const auto items = document.find("items"); items != document.end() && items->is_object()) {
        for (const auto& [form, value] : items->items()) {
            ItemRule rule;
            const auto actors = value.is_object() ? value.find("actors") : value.end();
            bool ok = value.is_object() && value.value("place", nlohmann::json{}).is_string() && detail::ReadConditions(value, rule.hideWhen) &&
                      value.value("count", nlohmann::json(1U)).is_number_unsigned() && value.value("always", nlohmann::json(false)).is_boolean() &&
                      (actors == value.end() || (actors->is_array() && std::ranges::all_of(*actors, [](const auto& a) { return a.is_string(); })));
            if (ok) {
                rule.place = value["place"].template get<std::string>();
                rule.count = std::max(1U, value.value("count", 1U));
                rule.always = value.value("always", false);
                if (actors != value.end())
                    for (const auto& actor : *actors) rule.actors.push_back(Lower(actor.template get<std::string>()));
                ok = !rule.place.empty();
            }
            if (ok) {
                auto key = Lower(form);
                const auto same = std::ranges::find(catalog.items, key, &std::pair<std::string, ItemRule>::first);
                if (same != catalog.items.end()) same->second = std::move(rule);
                else catalog.items.emplace_back(std::move(key), std::move(rule));
            }
            else problems.emplace_back("bad item " + form);
        }
    }
}

namespace detail {
inline nlohmann::ordered_json Rounded(Vec3 v)
{
    const auto round = [](float x) { return std::round(static_cast<double>(x) * 100) / 100; };
    return { round(v.x), round(v.y), round(v.z) };
}

// One line, spaced as the catalog files are: {"bone": "Chest", "pos": [1, 2, 3]}.
inline std::string Compact(const nlohmann::ordered_json& json)
{
    std::string text;
    if (json.is_object()) {
        for (const auto& [key, value] : json.items()) text += (text.empty() ? "" : ", ") + nlohmann::ordered_json(key).dump() + ": " + Compact(value);
        return "{" + text + "}";
    }
    if (json.is_array()) {
        for (const auto& value : json) text += (text.empty() ? "" : ", ") + Compact(value);
        return "[" + text + "]";
    }
    return json.dump();
}
}

// Writes what the placement editor changes (pos, rot, fit, rest, swing, lean, hideWhen) into `rig`'s `key` in a catalog
// file, keeping the entry's other fields and the file's order. A missing rig or entry is added.
inline void Write(nlohmann::ordered_json& document, std::string_view rig, std::string_view marker, std::string_view key, const Placement& placement)
{
    if (!document.is_object()) document = nlohmann::ordered_json::object();
    auto& rigs = document["rigs"];
    if (!rigs.is_array()) rigs = nlohmann::ordered_json::array();
    auto row = std::ranges::find_if(rigs, [&](const auto& r) { return r.is_object() && r.value("name", "") == rig; });
    if (row == rigs.end()) {
        rigs.push_back({ { "name", rig }, { "marker", marker }, { "placements", nlohmann::ordered_json::object() } });
        row = std::prev(rigs.end());
    }
    auto& placements = (*row)["placements"];
    if (!placements.is_object()) placements = nlohmann::ordered_json::object();
    auto& entry = placements[std::string{ key }];
    if (!entry.is_object()) entry = { { "bone", placement.bone }, { "out", detail::Rounded(placement.out) } };
    entry["pos"] = detail::Rounded(placement.pos);
    entry["rot"] = detail::Rounded(placement.rot);
    const auto set = [&](const char* name, std::optional<float> value) {
        if (value) entry[name] = std::round(static_cast<double>(*value) * 100) / 100;
        else entry.erase(name);
    };
    set("fit", placement.fit);
    set("rest", placement.rest);
    set("swing", placement.swing ? std::optional{ placement.swing } : std::nullopt);
    set("lean", placement.lean ? std::optional{ placement.lean } : std::nullopt);
    nlohmann::ordered_json conditions = nlohmann::ordered_json::array();
    for (std::size_t n = 0; n < kConditionNames.size(); ++n)
        if (placement.hideWhen & (1U << n)) conditions.push_back(kConditionNames[n]);
    if (conditions.empty()) entry.erase("hideWhen");
    else entry["hideWhen"] = conditions;
}

// A catalog file as ours are laid out: one placement, weapon or actor per line.
inline std::string Format(const nlohmann::ordered_json& document)
{
    std::string text = "{\n";
    bool firstKey = true;
    for (const auto& [name, value] : document.items()) {
        text += (firstKey ? "" : ",\n") + ("  " + nlohmann::ordered_json(name).dump()) + ": ";
        firstKey = false;
        if (name == "rigs" && value.is_array()) {
            text += "[\n";
            for (std::size_t r = 0; r < value.size(); ++r) {
                const auto& rig = value[r];
                std::string head;
                for (const auto& [field, item] : rig.items())
                    if (field != "placements") head += nlohmann::ordered_json(field).dump() + ": " + detail::Compact(item) + ", ";
                text += "    { " + head + "\"placements\": {\n";
                std::size_t n = 0;
                for (const auto& [key, placement] : rig.value("placements", nlohmann::ordered_json::object()).items())
                    text += (n++ ? ",\n" : "") + ("      " + nlohmann::ordered_json(key).dump()) + ": " + detail::Compact(placement);
                text += std::string{ n ? "\n" : "" } + "    } }" + (r + 1 < value.size() ? ",\n" : "\n");
            }
            text += "  ]";
        } else if (value.is_object() && !value.empty()) {
            text += "{\n";
            std::size_t n = 0;
            for (const auto& [key, item] : value.items()) text += (n++ ? ",\n" : "") + ("    " + nlohmann::ordered_json(key).dump()) + ": " + detail::Compact(item);
            text += "\n  }";
        } else {
            text += detail::Compact(value);
        }
    }
    return text + "\n}\n";
}

}  // namespace b21hs::rules
