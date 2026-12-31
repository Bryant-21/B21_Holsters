#include "pch.h"
#include "Holsters.h"

#include "GameIDs.h"
#include "HolsterRules.h"
#include "Settings.h"
#include "UiText.h"

#include "fusionframework/Config.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Paths.h"
#include "fusionframework/PluginCatalog.h"
#include "fusionframework/Task.h"
#include "fusionframework/tes/ShieldEquipment.h"
#include "fusionui/fo4/MenuRefs.h"

#include <RE/B/BGSModelMaterialSwap.h>
#include <RE/B/BSEffectShaderProperty.h>
#include <RE/B/BSLightingShaderProperty.h>
#include <RE/B/BSModelDB.h>
#include <RE/B/BSUtilities.h>
#include <RE/B/BSVisit.h>
#include <RE/N/NiCloningProcess.h>
#include <RE/P/PowerArmor.h>

#include <DirectXPackedVector.h>

#include <charconv>
#include <future>
#include <unordered_set>

namespace b21hs::holsters {
namespace {
using rules::Apply;
using rules::Class;
using rules::Frame;
using rules::Slot;
using rules::Then;

struct Loaded {
    rules::Catalog catalog;
    std::unordered_map<RE::TESFormID, rules::WeaponRule> weapons;
    std::vector<std::pair<const RE::BGSKeyword*, rules::WeaponRule>> weaponKeywords;
    std::unordered_map<RE::TESFormID, rules::ActorRule> actors;  // an NPC or a race
    struct ItemShown {
        const RE::TESForm* form{};        // or
        const RE::BGSKeyword* keyword{};  // any carried item with it
        const rules::ItemRule* rule{};
        std::vector<RE::TESFormID> actors;
    };
    std::vector<ItemShown> items;
    std::map<std::filesystem::path, std::filesystem::file_time_type> stamp;
    std::uint32_t generation{};
};

struct Item {
    Slot slot{};
    Class cls{};
    const RE::TESForm* form{};
    RE::NiAVObject* source{};        // the live 3D (copied only for a shield); null: always shown
    const char* model{};             // the owning form's path
    RE::BGSObjectInstanceExtra* objectMods{};  // a weapon's object mods, built onto `model`
    RE::TBO_InstanceData* instance{};
    const rules::WeaponRule* rule{};
    const rules::ItemRule* itemRule{};  // set: an item at its Item.<place> placement, not a holster slot
    bool hideSource{};               // a shield: the arm copy hides while the back copy shows
    bool leftHand{};
    float size{ 1.0F };              // of the model's real size
    std::int8_t order{ -1 };         // a favorite's quick key: it keeps its slot whether or not it is the one in the hand
    bool operator==(const Item&) const = default;
};

struct Shown {
    Item item;
    RE::NiPointer<RE::NiAVObject> source;
    // Held, so that a workbench's new instance data cannot reuse the address `item` is compared by.
    RE::BSTSmartPointer<RE::TBO_InstanceData> instance;
    RE::NiPointer<RE::NiAVObject> node;
    RE::BSModelDB::HandelListHead handles{};  // keeps the object mods' models loaded
    std::uint32_t hideWhen{};  // Condition bits from the placement, the weapon and the actor
    rules::Local rest;   // the placement, before the sway
    rules::Vec3 pivot;   // the hang point, bone space
    rules::Strap strap;
    rules::Sway sway;
    rules::Pendulum hung;  // a belt item hangs free instead
    // The weapon centre in the world at the last two engine updates, to read the bone's acceleration.
    rules::Vec3 seen, speed, accel, hook;
    rules::Vec3 place, travel;  // the actor's position at the last sample, and its speed then
    int samples{};
    std::chrono::steady_clock::time_point at;
};

struct ActorState {
    RE::NiAVObject* root{};
    const rules::Rig* rig{};
    const rules::ActorRule* rule{};
    std::uint32_t generation{};
    std::size_t worn{};  // which armor 3D the placements were measured against
    RE::NiPointer<RE::NiAVObject> handBone;
    std::vector<Shown> shown;
    // The location `settlement` was read for: a keyword walk up the parents only when it changes.
    const RE::BGSLocation* location{};
    bool settlement{};
};

// The placement editor's side: the settings page (render thread) reads and edits these under `editMutex`.
std::mutex editMutex;
std::vector<editor::Entry> entries;  // what the page shows
std::vector<editor::Entry> pending;  // edits the game thread has not put on the catalog yet
std::vector<editor::Entry> edited;   // unsaved
bool revert{};
// The body the page is showing, and when it last asked for it.
std::string stageRig;
std::chrono::steady_clock::time_point stageAsked;
std::unordered_map<std::string, std::shared_ptr<const mannequin::Body>> bodies;  // by rig; null: no loaded race has one
std::shared_ptr<const mannequin::Weapons> stageWeapons;

bool Same(const editor::Entry& a, const editor::Entry& b)
{
    return a.rig == b.rig && a.key == b.key;
}

void Upsert(std::vector<editor::Entry>& list, const editor::Entry& entry)
{
    if (const auto it = std::ranges::find_if(list, [&](const auto& e) { return Same(e, entry); }); it != list.end()) *it = entry;
    else list.push_back(entry);
}

// Game thread only.
Loaded loaded;
settings::Values values;
std::unordered_map<RE::TESFormID, ActorState> states;
const RE::BGSKeyword* pistolKeyword{};
const RE::BGSKeyword* heavyKeyword{};
const RE::BGSKeyword* settlementKeyword{};

std::filesystem::path Folder()
{
    return fusionframework::paths::GameRoot() / L"Data" / L"F4SE" / L"Plugins" / L"B21_Holsters" / L"Placements";
}

// The editor saves into these (catalog/Placements, xmake.lua) and never into another mod's file.
constexpr std::array<std::string_view, 2> kOwnPlacements{ "Fallout4.esm.json", "SeventySix.esm.json" };
// Named after no plugin, so LoadDocuments skips it; LoadCatalog merges it after every catalog, so it wins.
constexpr std::string_view kUserEdits = "UserEdits.json";

// Every file with its time: a newest-time stamp misses a deleted older file or a restored one.
std::map<std::filesystem::path, std::filesystem::file_time_type> Stamp()
{
    std::error_code error;
    std::map<std::filesystem::path, std::filesystem::file_time_type> files;
    for (const auto& entry : std::filesystem::directory_iterator(Folder(), error)) files[entry.path()] = entry.last_write_time(error);
    return files;
}

// "XXXXXX:plugin" -> runtime form id, 0 when the plugin is not loaded.
RE::TESFormID FormId(std::string_view key)
{
    const auto colon = key.find(':');
    std::uint32_t local = 0;
    if (colon == std::string_view::npos || std::from_chars(key.data(), key.data() + colon, local, 16).ptr != key.data() + colon) return 0;
    return fusionframework::forms::LookupFormID(local, key.substr(colon + 1));
}

void LoadCatalog()
{
    loaded.catalog = {};
    loaded.weapons.clear();
    loaded.weaponKeywords.clear();
    loaded.actors.clear();
    std::unordered_map<std::string, std::string> origin;  // "rig\nkey" -> the last file that set it
    const auto apply = [&](const nlohmann::json& json, const std::string& file) {
        std::vector<std::string> problems;
        rules::Merge(loaded.catalog, json, problems);
        for (const auto& problem : problems) spdlog::warn("placements {}: {}", file, problem);
        for (const auto& rig : json.value("rigs", nlohmann::json::array()))
            if (rig.is_object() && rig.contains("name") && rig["name"].is_string() && rig.contains("placements") && rig["placements"].is_object())
                for (const auto& [key, value] : rig["placements"].items()) origin[rig.value("name", "") + "\n" + key] = file;
    };
    for (const auto& document : fusionframework::catalog::LoadDocuments("B21_Holsters", "Placements")) apply(document.json, document.plugin + ".json");
    if (std::ifstream in{ Folder() / kUserEdits }; in) {
        if (const auto edits = nlohmann::json::parse(in, nullptr, false); edits.is_object()) apply(edits, std::string{ kUserEdits });
        else spdlog::warn("placements {}: not a valid JSON object; skipped", kUserEdits);
    }
    {
        const std::scoped_lock lock{ editMutex };
        // Unsaved edits outlive a reload, so tuning one file while another changes keeps them.
        for (const auto& entry : edited)
            for (auto& rig : loaded.catalog.rigs)
                if (rig.name == entry.rig) rig.placements[entry.key] = entry.placement;
        entries.clear();
        for (const auto& rig : loaded.catalog.rigs) {
            std::vector<std::string> keys;
            for (const auto& [key, placement] : rig.placements) keys.push_back(key);
            std::ranges::sort(keys);
            for (const auto& key : keys)
                entries.push_back({ rig.name, rig.marker, key, origin[rig.name + "\n" + key], rig.placements.at(key) });
        }
    }
    for (const auto& [key, rule] : loaded.catalog.weapons) {
        if (key.starts_with("kw:")) {
            if (const auto* keyword = RE::TESForm::GetFormByEditorID<RE::BGSKeyword>(RE::BSFixedString{ key.substr(3) })) loaded.weaponKeywords.emplace_back(keyword, rule);
        } else if (const auto id = FormId(key)) {
            loaded.weapons[id] = rule;
        }
    }
    for (const auto& [key, rule] : loaded.catalog.actors)
        if (const auto id = FormId(key)) loaded.actors[id] = rule;
    loaded.items.clear();
    for (const auto& [key, rule] : loaded.catalog.items) {
        Loaded::ItemShown item{ .rule = &rule };
        if (key.starts_with("kw:")) item.keyword = RE::TESForm::GetFormByEditorID<RE::BGSKeyword>(RE::BSFixedString{ key.substr(3) });
        else if (const auto id = FormId(key)) item.form = RE::TESForm::GetFormByID(id);
        if (!item.form && !item.keyword) continue;
        for (const auto& actor : rule.actors)
            if (const auto id = FormId(actor)) item.actors.push_back(id);
        loaded.items.push_back(std::move(item));
    }
    loaded.stamp = Stamp();
    ++loaded.generation;
    spdlog::info("placements: {} rigs, {} weapon rules, {} actor rules, {} items", loaded.catalog.rigs.size(),
        loaded.weapons.size() + loaded.weaponKeywords.size(), loaded.actors.size(), loaded.items.size());
}

// The NPC's own rule wins over its race's.
const rules::ActorRule* RuleFor(RE::Actor& actor)
{
    for (const auto* form : { static_cast<const RE::TESForm*>(actor.GetNPC()), static_cast<const RE::TESForm*>(actor.GetVisualsRace()) })
        if (const auto it = form ? loaded.actors.find(form->GetFormID()) : loaded.actors.end(); it != loaded.actors.end()) return &it->second;
    return nullptr;
}

const rules::Adjust* SlotRule(const rules::ActorRule* rule, Slot slot)
{
    if (!rule) return nullptr;
    const auto it = rule->slots.find(slot);
    return it != rule->slots.end() ? &it->second : nullptr;
}

bool HasBone(RE::NiAVObject& root, const std::string& name)
{
    const RE::BSFixedString fixed{ name };
    if (const auto* flat = RE::BSUtilities::GetFlattenedBoneTree(&root); flat && flat->boneMap.contains(fixed)) return true;
    return root.GetObjectByName(fixed) != nullptr;
}

const rules::Rig* RigFor(RE::NiAVObject& root)
{
    for (const auto& rig : loaded.catalog.rigs)
        if (HasBone(root, rig.marker)) return &rig;
    return nullptr;
}

RE::NiPointer<RE::NiAVObject> Copy(RE::NiAVObject& source)
{
    RE::NiCloningProcess cloning{};
    cloning.copyType = RE::NiCloningProcess::CopyType::kCopyExact;
    cloning.scale = { 1.0F, 1.0F, 1.0F };
    RE::NiPointer<RE::NiObject> copy{ source.CreateClone(cloning) };
    // NiObject::Clone calls ProcessClone on the source after its virtual CreateClone.
    source.ProcessClone(cloning);
    return RE::NiPointer<RE::NiAVObject>{ copy ? copy->IsNode() : nullptr };
}

RE::NiPointer<RE::NiNode> Model(const char* path)
{
    RE::BSModelDB::DBTraits::ArgsType args{};
    args.prepareAfterLoad = true;
    args.performProcess = true;
    args.loadTextures = true;
    RE::NiPointer<RE::NiNode> model;
    if (!path || !*path || RE::BSModelDB::Demand(path, &model, args) != RE::BSResource::ErrorCode::kNone) return nullptr;
    return model;
}

RE::NiPointer<RE::NiAVObject> LoadModel(const char* path)
{
    const auto model = Model(path);
    return model ? Copy(*model) : nullptr;
}

// A skin can replace a weapon's whole model. Fusion Framework swaps it only where the game itself loads the weapon.
const char* SkinnedModel(const RE::BGSObjectInstanceExtra* mods, const char* path)
{
    using Fn = const char* (*)(const RE::BGSObjectInstanceExtra*, const char*);
    static const auto skinned = [] {
        const auto core = REX::W32::GetModuleHandleW(L"FusionFramework.dll");
        return core ? reinterpret_cast<Fn>(REX::W32::GetProcAddress(core, "FusionFramework_SkinnedModel")) : nullptr;
    }();
    const char* replacement = skinned && mods ? skinned(mods, path) : nullptr;
    return replacement ? replacement : path;
}

rules::Vec3 Vec(const RE::NiPoint3& point)
{
    return { point.x, point.y, point.z };
}

Frame FrameOf(const RE::NiTransform& transform)
{
    Frame frame{ .translate = Vec(transform.translate), .scale = transform.scale };
    // FO4 stores a rotation transposed: row r is the image of local axis r.
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) frame.rotate[r * 3 + c] = transform.rotate[c][r];
    return frame;
}

// Adds the model bounds of the visible geometry under `object`, in the space of `root`; `frame` maps `object` into it.
void AddParts(RE::NiAVObject& object, const Frame& frame, const RE::NiAVObject& root, std::vector<rules::Part>& parts)
{
    if (auto* geometry = object.IsGeometry()) {
        const bool effect = netimmerse_cast<const RE::BSEffectShaderProperty*>(geometry->properties[1].get()) != nullptr;
        const auto add = [&](const RE::NiBound& model, const Frame& space) {
            parts.push_back({ { Apply(space, Vec(model.center)), model.fRadius * space.scale }, effect });
        };
        const auto* skin = reinterpret_cast<const game::SkinInstance*>(geometry->skinInstance.get());
        if (!skin) {
            add(geometry->modelBound, frame);
        } else if (skin->boneData && skin->boneData->data.size() == skin->bones.size()) {
            // A skinned weapon (a bow) has no model bound: each of its bones carries the bound of what it moves.
            for (std::uint32_t n = 0; n < skin->bones.size(); ++n) {
                const auto* bone = skin->bones[n];
                Frame space;
                for (; bone && bone != &root; bone = bone->parent) space = Then(FrameOf(bone->local), space);
                if (bone) add(skin->boneData->data[n].bound, space);
            }
        }
    }
    auto* node = object.IsNode();
    if (!node) return;
    for (const auto& child : node->children)
        if (child && !child->GetAppCulled()) AddParts(*child, Then(frame, FrameOf(child->local)), root, parts);
}

// Some gun models move their own parts: the .44's swings its cylinder out as soon as it is in the scene. Held at the
// start and not removed: a model may need the first key to put a part in place.
void HoldParts(RE::NiAVObject& object)
{
    for (auto* controller = object.controllers.get(); controller; controller = controller->next.get())
        if (std::string_view{ controller->GetRTTI()->GetName() } == "NiTransformController") controller->frequency = 0;
}

// Converted Skyrim models, as the holster wants them.
void Prepare(RE::NiAVObject& model, Class cls)
{
    // Some Skyrim melee models carry the hand's grip turn on this node.
    if (auto* basis = RE::BSUtilities::GetObjectByName(&model, RE::BSFixedString{ "SkyrimWeaponBasis" }, true, false)) {
        // Not NiTransform::MakeIdentity: CommonLib's NiMatrix3::IDENTITY has three equal rows.
        basis->local.rotate.MakeIdentity();
        basis->local.translate = {};
    }
    if (cls != Class::Quiver) return;
    // An arrow model is the loose arrow plus, under ArrowQuiver, the quiver with its arrows: only that goes on the back.
    auto* quiver = RE::BSUtilities::GetObjectByName(&model, RE::BSFixedString{ "ArrowQuiver" }, true, false);
    if (auto* node = model.IsNode())
        for (const auto& child : node->children)
            if (child && child.get() != quiver) child->SetAppCulled(true);
}

// Calls `visit` with every vertex of the worn meshes that follow `bone`, in the bone's space. Skinned meshes are read
// in their bind pose and rigid ones through their local transforms, so the answer does not move with the animation.
template <class Visit>
void WornPoints(RE::NiAVObject& root, const RE::BipedAnim& biped, const RE::NiAVObject& bone, Visit&& visit)
{
    using FlatBone = RE::BSFlattenedBoneTree::FlattenedBone;
    const auto* flat = RE::BSUtilities::GetFlattenedBoneTree(&root);
    const auto self = flat ? flat->boneMap.find(bone.name) : decltype(flat->boneMap.find(bone.name)){};
    const std::int32_t index = flat && self != flat->boneMap.end() ? self->second : -1;
    const auto wornPart = [&](const RE::NiAVObject* node) {
        for (std::size_t n = 0; n < static_cast<std::size_t>(RE::BIPED_OBJECT::kEditorTotal); ++n) {
            const auto& object = biped.object[n];
            if (object.partClone.get() == node && object.parent.object && object.parent.object->Is(RE::ENUM_FORM_ID::kARMO)) return true;
        }
        return false;
    };
    // A skin's bones are raw pointers that nothing clears, so one may be freed: only compared, never read to find its parent.
    const auto* hub = bone.IsNode();
    const auto hangsFromBone = [&](const RE::NiAVObject* node) {
        return node && hub && std::ranges::any_of(hub->children, [&](const auto& child) { return child.get() == node; });
    };
    RE::BSVisit::TraverseScenegraphGeometries(&root, [&](RE::BSGeometry* geometry) {
        const auto* shape = geometry->IsTriShape();
        const auto* skin = reinterpret_cast<const game::SkinInstance*>(geometry->skinInstance.get());
        const auto* drawn = static_cast<const RE::BSGraphics::TriShape*>(geometry->rendererData);
        const auto* buffer = drawn ? drawn->vertexBuffer : nullptr;
        auto desc = geometry->vertexDesc;
        const std::size_t stride = desc.GetSize();
        if (!shape || geometry->IsDynamicTriShape() || geometry->GetAppCulled() || (skin && (!skin->boneData ||
            skin->boneData->data.size() != skin->transforms.size())) || !buffer || !buffer->data || buffer->invalidCpuData || stride < 12 ||
            buffer->dataSize < shape->numVertices * stride)
            return RE::BSVisitControl::kContinue;
        Frame toBone;
        if (skin) {
            // A skin names its bones by their world transforms, which on a human skeleton live in the flattened tree.
            // Bodies are weighted to helper bones (`_skin`) under the main ones, so a child of `bone` stands in for it.
            int best = 0;
            for (std::uint32_t n = 0; n < skin->transforms.size() && best < 3; ++n) {
                const auto* world = skin->transforms[n];
                const auto* entry = reinterpret_cast<const FlatBone*>(reinterpret_cast<const std::byte*>(world) - offsetof(FlatBone, world));
                const bool flattened = flat && world && entry >= flat->bone && entry < flat->bone + flat->boneCount;
                const auto& bind = skin->boneData->data[n].transform;
                if (world == &bone.world || (flattened && entry - flat->bone == index)) {
                    best = 3;
                    toBone = FrameOf(bind);
                    continue;
                }
                // A helper bone is an entry in the tree or, when it is not flattened, a node of its own.
                const auto* node = skin->bones[n];
                const bool child = flattened ? index >= 0 && entry->parent == index : hangsFromBone(node);
                if (!child) continue;
                const int rank = std::string_view{ (flattened ? entry->name : node->name).c_str() }.ends_with("_skin") ? 2 : 1;
                if (rank <= best) continue;
                best = rank;
                toBone = Then(FrameOf(flattened ? entry->local : node->local), FrameOf(bind));
            }
            if (!best) return RE::BSVisitControl::kContinue;
        } else {
            // A rigid worn part (a backpack hung from its `Prn` bone) counts when it hangs from `bone` or a bone
            // directly under it, as a skin does. A hand weapon or a holstered copy is no worn part.
            toBone = FrameOf(geometry->local);
            int above = -1;  // nodes between the worn part and `bone`
            const RE::NiAVObject* node = geometry->parent;
            for (; node && node != &bone; node = node->parent) {
                if (above >= 0) ++above;
                else if (wornPart(node)) above = 0;
                toBone = Then(FrameOf(node->local), toBone);
            }
            if (!node || above < 0 || above > 1) return RE::BSVisitControl::kContinue;
        }
        const bool full = desc.HasFlag(RE::BSGraphics::Vertex::VF_FULLPREC);
        const auto* vertex = static_cast<const std::uint8_t*>(buffer->data);
        for (std::uint32_t n = 0; n < shape->numVertices; ++n, vertex += stride) {
            rules::Vec3 point;
            if (full) {
                std::memcpy(&point, vertex, sizeof(point));
            } else {
                std::uint16_t half[3];
                std::memcpy(half, vertex, sizeof(half));
                using DirectX::PackedVector::XMConvertHalfToFloat;
                point = { XMConvertHalfToFloat(half[0]), XMConvertHalfToFloat(half[1]), XMConvertHalfToFloat(half[2]) };
            }
            visit(Apply(toBone, point));
        }
        return RE::BSVisitControl::kContinue;
    });
}

// Some items are another item's model in other materials (Nuka-Cola flavours), and that model alone can name none of its own.
void SwapMaterials(RE::NiAVObject& model, const RE::TESForm& form)
{
    const auto* armor = form.As<RE::TESObjectARMO>();
    const auto* swap = armor ? &armor->worldModel[0] : form.As<RE::BGSModelMaterialSwap>();
    if (swap && (swap->swapForm || swap->colorRemappingIndex != std::numeric_limits<float>::max())) game::ApplyMaterialSwap(model, *swap);
}

// Builds a weapon's object mods onto a copy of its base model, as the engine does for the weapon in the hand.
void AttachMods(RE::Actor& owner, RE::NiAVObject& model, RE::BGSObjectInstanceExtra* mods, RE::TBO_InstanceData* data, RE::BSModelDB::HandelListHead& handles)
{
    if (auto* root = model.IsNode(); root && mods) {
        RE::BSModelDB::DBTraits::ArgsType args{};
        args.prepareAfterLoad = true;
        args.useErrorMarker = true;
        args.performProcess = true;
        args.loadTextures = true;
        game::LoadAndAttach3D(*mods, *root, args, owner, handles, data);
    }
    if (data) data->PostAttach3D(&model, &owner);
}

void Clear(ActorState& state)
{
    for (auto& shown : state.shown) {
        // A destroyed skeleton clears its children's parent, so a set parent is alive.
        if (shown.node && shown.node->parent) shown.node->parent->DetachChild(shown.node.get());
        if (shown.item.hideSource) shown.source->SetAppCulled(false);
        if (shown.handles.head) game::Clear(shown.handles);
    }
    state.shown.clear();
}

struct Kind {
    Class cls{ Class::None };
    const rules::WeaponRule* rule{};
};

Kind Classified(const RE::BGSObjectInstance& instance)
{
    const auto* weapon = instance.object->As<RE::TESObjectWEAP>();
    const auto* keywords = static_cast<const RE::BGSKeywordForm*>(weapon);
    const auto* data = instance.instanceData.get();
    Kind kind;
    if (const auto it = loaded.weapons.find(weapon->GetFormID()); it != loaded.weapons.end()) {
        kind.rule = &it->second;
    } else {
        for (const auto& [keyword, rule] : loaded.weaponKeywords) {
            if (!keywords->HasKeyword(keyword, data)) continue;
            kind.rule = &rule;
            break;
        }
    }
    if (kind.rule && kind.rule->hide) return kind;
    kind.cls = kind.rule && kind.rule->cls != Class::None
                   ? kind.rule->cls
                   : rules::Classify(static_cast<std::uint8_t>(weapon->weaponData.type.get()),
                         pistolKeyword && keywords->HasKeyword(pistolKeyword, data), heavyKeyword && keywords->HasKeyword(heavyKeyword, data));
    const rules::Classes on{ .pistols = values.pistols, .rifles = values.rifles, .heavy = values.heavyGuns, .oneHand = values.oneHandMelee,
        .twoHand = values.twoHandMelee, .knives = values.knives, .bows = values.bows };
    if (!rules::Allowed(kind.cls, on)) kind.cls = Class::None;
    return kind;
}

// Stored weapons, built from the inventory. The player's are the favorited ones: the one in the hand takes its quick
// key's place in the order. An NPC's are all it carries, after the equipped one.
void AddCarried(RE::Actor& actor, std::vector<Item>& items, bool favoritesOnly)
{
    auto* inventory = actor.inventoryList;
    if (!inventory) return;
    const RE::BSAutoReadLock lock{ inventory->rwLock };
    for (const auto& entry : inventory->data) {
        auto* weapon = entry.object ? entry.object->As<RE::TESObjectWEAP>() : nullptr;
        if (!weapon) continue;
        for (const auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get()) {
            const auto* favorite = stack->extra ? stack->extra->GetByType<RE::ExtraFavorite>() : nullptr;
            if (favoritesOnly && !favorite) continue;
            if (stack->IsEquipped()) {
                if (!favorite) continue;
                const auto held = std::ranges::find_if(items, [&](const Item& item) { return item.source && item.form == weapon && item.order < 0; });
                if (held != items.end()) held->order = favorite->quickkeyIndex;
                continue;
            }
            const auto* instance = stack->extra ? stack->extra->GetByType<RE::ExtraInstanceData>() : nullptr;
            auto* data = instance ? instance->data.get() : nullptr;
            const auto kind = Classified(RE::BGSObjectInstance{ weapon, data });
            const auto* model = weapon->GetModel();
            if (kind.cls == Class::None || !model || !*model) continue;
            items.push_back({ .cls = kind.cls, .form = weapon, .model = model,
                .objectMods = stack->extra ? stack->extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr, .instance = data, .rule = kind.rule,
                .order = favorite ? favorite->quickkeyIndex : std::int8_t{ -1 } });
        }
    }
}

// Catalog items the actor carries (not worn) or always shows, one per place, in catalog order.
void AddItems(RE::Actor& actor, std::vector<Item>& items)
{
    if (loaded.items.empty()) return;
    const auto* npc = actor.GetNPC();
    const auto* race = actor.GetVisualsRace();
    std::unordered_map<const RE::TESForm*, std::uint32_t> carried;
    if (auto* inventory = actor.inventoryList) {
        const RE::BSAutoReadLock lock{ inventory->rwLock };
        for (const auto& entry : inventory->data)
            for (const auto* stack = entry.stackData.get(); entry.object && stack; stack = stack->nextStack.get())
                if (!stack->IsEquipped()) carried[entry.object] += stack->GetCount();
    }
    std::unordered_set<std::string_view> used;
    for (const auto& shown : loaded.items) {
        const auto& rule = *shown.rule;
        if (used.contains(rule.place)) continue;
        // A restriction whose actors are all unloaded matches nobody, not everybody.
        if (!rule.actors.empty() && std::ranges::none_of(shown.actors, [&](RE::TESFormID id) {
                return (npc && npc->GetFormID() == id) || (race && race->GetFormID() == id);
            }))
            continue;
        const RE::TESForm* form = rule.always ? shown.form : nullptr;
        if (!rule.always) {
            for (const auto& [object, count] : carried) {
                const auto* keywords = shown.keyword ? object->As<RE::BGSKeywordForm>() : nullptr;
                if (count < rule.count || (object != shown.form && !(keywords && keywords->HasKeyword(shown.keyword, nullptr)))) continue;
                form = object;
                break;
            }
        }
        const auto* model = form && form->As<RE::TESModel>() ? form->As<RE::TESModel>()->GetModel() : nullptr;
        if (!model || !*model) continue;
        used.insert(rule.place);
        items.push_back({ .slot = Slot::Count, .form = form, .model = model, .itemRule = &rule });
    }
}

// The player's equipped grenade or mine at Item.Grenade, and favorited aid and other items at Item.Pouch1-4 in quick-key order.
void AddPlayerKit(RE::Actor& actor, std::vector<Item>& items)
{
    static const rules::ItemRule grenadeRule{ .place = "Grenade" };
    static const std::array<rules::ItemRule, 4> pouchRules{ { { .place = "Pouch1" }, { .place = "Pouch2" }, { .place = "Pouch3" }, { .place = "Pouch4" } } };
    auto* inventory = actor.inventoryList;
    if (!inventory) return;
    const auto modelOf = [](const RE::TESForm* form) {
        // An armor's world model is the one it drops as, not a TESModel of its own.
        const auto* armor = form->As<RE::TESObjectARMO>();
        const auto* model = armor ? armor->worldModel[0].GetModel() : form->As<RE::TESModel>() ? form->As<RE::TESModel>()->GetModel() : nullptr;
        return model && *model ? model : nullptr;
    };
    // Kept, as an item is compared by its rule's address.
    static std::unordered_map<const RE::TESForm*, rules::WeaponRule> hangs;
    const auto hang = [](const RE::TESForm* form) -> const rules::WeaponRule* {
        const auto* object = form->As<RE::TESBoundObject>();
        if (!object) return nullptr;
        const auto& [low, high] = object->boundData;
        const rules::Vec3 size{ static_cast<float>(high.x - low.x), static_cast<float>(high.y - low.y), static_cast<float>(high.z - low.z) };
        return &hangs.try_emplace(form, rules::WeaponRule{ rules::Hang(size) }).first->second;
    };
    const float size = static_cast<float>(values.beltItemSize) / 100;
    std::vector<std::pair<std::int8_t, const RE::TESForm*>> pouched;
    const RE::BSAutoReadLock lock{ inventory->rwLock };
    for (const auto& entry : inventory->data) {
        const auto* form = entry.object;
        if (!form) continue;
        const auto* weapon = form->As<RE::TESObjectWEAP>();
        const bool grenade = values.grenade && weapon &&
                             (weapon->weaponData.type.get() == RE::WEAPON_TYPE::kGrenade || weapon->weaponData.type.get() == RE::WEAPON_TYPE::kMine);
        const bool alchemy = form->Is(RE::ENUM_FORM_ID::kALCH);
        if (!grenade && !rules::Pouched(weapon, alchemy, false, values.aid, values.otherFavorites)) continue;
        for (const auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get()) {
            const auto* favorite = stack->extra ? stack->extra->GetByType<RE::ExtraFavorite>() : nullptr;
            if (grenade && stack->IsEquipped()) {
                if (const auto* model = modelOf(form)) items.push_back({ .slot = Slot::Count, .form = form, .model = model, .rule = hang(form), .itemRule = &grenadeRule, .size = size });
                break;
            }
            if (favorite && rules::Pouched(weapon, alchemy, stack->IsEquipped(), values.aid, values.otherFavorites)) {
                pouched.emplace_back(favorite->quickkeyIndex, form);
                break;
            }
        }
    }
    std::ranges::sort(pouched, {}, &decltype(pouched)::value_type::first);
    auto pouch = pouchRules.begin();
    for (const auto& [order, form] : pouched) {
        if (pouch == pouchRules.end()) break;
        if (const auto* model = modelOf(form)) items.push_back({ .slot = Slot::Count, .form = form, .model = model, .rule = hang(form), .itemRule = &*pouch++, .size = size });
    }
}

bool Carries(RE::Actor& actor, const RE::TESForm* form)
{
    auto* inventory = actor.inventoryList;
    if (!inventory) return false;
    const RE::BSAutoReadLock lock{ inventory->rwLock };
    return std::ranges::any_of(inventory->data, [&](const auto& entry) { return entry.object == form && entry.stackData; });
}

// What the actor should show; `worn` changes when the worn armor's 3D does.
std::vector<Item> Collect(RE::Actor& actor, const RE::BipedAnim& biped, const rules::ActorRule* rule, bool corpse, std::size_t& worn, bool& handWeapon)
{
    constexpr auto kBodySlots = static_cast<std::size_t>(RE::BIPED_OBJECT::kEditorTotal);
    constexpr auto kObjects = static_cast<std::size_t>(RE::BIPED_OBJECT::kTotal);
    std::vector<Item> items;
    const auto* shield = values.shieldOnBack ? fusionframework::tes::EquippedShield(actor) : nullptr;
    for (const bool rightHand : { true, false }) {
        for (std::size_t n = 0; n < kObjects; ++n) {
            const auto& object = biped.object[n];
            auto* form = object.parent.object;
            auto* part = object.partClone.get();
            if (!form || !part || (n >= kBodySlots) != rightHand) continue;
            if (form->Is(RE::ENUM_FORM_ID::kWEAP)) {
                handWeapon |= rightHand;
                const auto kind = Classified(object.parent);
                const char* weaponModel = object.part ? object.part->GetModel() : nullptr;
                if (kind.cls == Class::None || !weaponModel || !*weaponModel) continue;
                // A corpse's biped can keep the weapon it dropped on death, or one just looted.
                if (corpse && !Carries(actor, form)) continue;
                items.push_back({ .cls = kind.cls, .form = form, .source = part, .model = weaponModel, .objectMods = object.modExtra,
                    .instance = object.parent.instanceData.get(), .rule = kind.rule, .leftHand = !rightHand });
                if (!rightHand || kind.cls != Class::Bow || !values.quiver) continue;
                const auto* ammo = actor.GetCurrentAmmo(RE::BGSEquipIndex{ 0 });
                const auto* model = ammo ? ammo->GetModel() : nullptr;
                if (!model || !*model) continue;
                items.push_back({ .cls = Class::Quiver, .form = ammo, .model = model });
            } else if (form->Is(RE::ENUM_FORM_ID::kARMO)) {
                worn = worn * 31 + reinterpret_cast<std::uintptr_t>(part) + n;
                if (form != shield) continue;
                items.push_back({ .cls = Class::Shield, .form = form, .source = part, .hideSource = true });
            }
        }
    }
    if (actor.IsPlayerRef() ? values.favorites : values.npcCarried) AddCarried(actor, items, actor.IsPlayerRef());
    std::vector<rules::Favorite> favorites;
    for (const auto& item : items) favorites.push_back({ item.form, item.order, item.source != nullptr });
    for (std::size_t n = items.size(); n-- > 0;)
        if (rules::ShownElsewhere(favorites, n)) items.erase(items.begin() + static_cast<std::ptrdiff_t>(n));
    std::ranges::stable_sort(items, {}, &Item::order);
    std::vector<rules::Wanted> wanted;
    for (const auto& item : items) wanted.push_back({ item.cls, item.leftHand, item.source != nullptr });
    const auto slots = rules::Assign(wanted);
    for (std::size_t n = 0; n < items.size(); ++n) items[n].slot = slots[n];
    std::erase_if(items, [&](const Item& item) {
        const auto* slotRule = SlotRule(rule, item.slot);
        return item.slot == Slot::Count || (slotRule && slotRule->hide);
    });
    AddItems(actor, items);
    if (actor.IsPlayerRef()) AddPlayerKit(actor, items);
    return items;
}

void Pose(RE::NiAVObject& node, const rules::Local& local)
{
    for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) node.local.rotate[r][c] = local.rotate[c * 3 + r];
    node.local.translate = { local.translate.x, local.translate.y, local.translate.z };
}

// Swings the copy on its strap from how its bone moved since the engine's last update. The engine places the copy
// from `local` with the rest of the skeleton on its next update, so nothing here updates nodes itself.
void Swing(Shown& shown, rules::Vec3 place, std::chrono::steady_clock::time_point now)
{
    const Frame bone = FrameOf(shown.node->parent->world);
    const rules::Vec3 centre = Apply(bone, shown.pivot + shown.strap.arm);
    if (shown.samples && centre == shown.seen) return;  // no engine update since the last pass
    // Timed by the clock, not the frame: a pass can miss a frame, and the bone then moved two frames' worth.
    const float dt = std::chrono::duration<float>(now - shown.at).count();
    shown.at = now;
    const rules::Vec3 speed = shown.samples ? (centre - shown.seen) * (1 / dt) : rules::Vec3{};
    const rules::Vec3 travel = shown.samples ? (place - shown.place) * (1 / dt) : rules::Vec3{};
    // A first sample, a hitch or a teleport: start measuring again.
    if (!shown.samples || dt > 0.1F || rules::Dot(speed, speed) > 3000.0F * 3000.0F) {
        shown.samples = 0;
        shown.accel = {};
        shown.hung = { .at = centre };
    } else if (shown.item.itemRule) {
        const rules::Vec3 hook = Apply(bone, shown.pivot), out = rules::Mul(bone.rotate, shown.strap.out);
        const float length = std::sqrt(rules::Dot(centre - hook, centre - hook));
        const int steps = static_cast<int>(std::ceil(dt * 120));
        for (int n = 1; n <= steps; ++n)
            rules::Step(shown.hung, shown.hook + (hook - shown.hook) * (static_cast<float>(n) / static_cast<float>(steps)), out, length, dt / static_cast<float>(steps));
        shown.sway.angle = rules::Between(shown.strap.arm, rules::Mul(rules::Transposed(bone.rotate), shown.hung.at - hook));
    } else if (shown.samples > 1) {
        // Positions differenced twice are noisy from frame to frame: smooth over about 50 ms.
        rules::Vec3 accel = (speed - shown.speed) * (1 / dt);
        // What is left of a hitch: no walk, run or landing pushes harder than this.
        constexpr float kMaxAccel = 4000.0F;
        if (const float size = std::sqrt(rules::Dot(accel, accel)); size > kMaxAccel) accel = accel * (kMaxAccel / size);
        shown.accel = shown.accel + (accel - shown.accel) * std::min(1.0F, dt / 0.05F);
        rules::Mat3 back{};
        for (std::size_t r = 0; r < 3; ++r)
            for (std::size_t c = 0; c < 3; ++c) back[r * 3 + c] = bone.rotate[c * 3 + r] / bone.scale;
        // Standing, the spring still runs, unpushed, so a swing from the last steps settles.
        const rules::Vec3 local = rules::Travelling(shown.travel, travel) ? rules::Mul(back, shown.accel) : rules::Vec3{};
        for (float left = dt; left > 0; left -= 1.0F / 120) rules::Step(shown.sway, shown.strap, local, std::min(left, 1.0F / 120));
    }
    shown.seen = centre;
    shown.hook = Apply(bone, shown.pivot);
    shown.speed = speed;
    shown.place = place;
    shown.travel = travel;
    ++shown.samples;
    const auto turn = rules::Turn(rules::Eased(shown.sway, shown.strap.max));
    Pose(*shown.node, { rules::Mul(turn, shown.rest.rotate), shown.pivot + rules::Mul(turn, shown.rest.translate - shown.pivot) });
}

void Rebuild(ActorState& state, RE::Actor& actor, RE::NiAVObject& root, const std::vector<Item>& items)
{
    Clear(state);
    const bool paired = std::ranges::any_of(items, [](const Item& item) { return item.slot == Slot::BackB; });
    for (const auto& item : items) {
        const auto* placement = item.itemRule ? rules::FindItem(*state.rig, item.itemRule->place) : rules::Find(*state.rig, item.slot, item.cls, paired);
        auto* bone = placement ? RE::BSUtilities::GetObjectByName(&root, RE::BSFixedString{ placement->bone }, true, false) : nullptr;
        auto* parent = bone ? bone->IsNode() : nullptr;
        // A weapon in the hand is built again, not copied: its animation poses the live 3D (a reload's rounds in the
        // hand, the bolt back) and a copy would keep that pose. The model's own pose is the one a dropped weapon shows.
        const bool copied = item.source && !item.form->Is(RE::ENUM_FORM_ID::kWEAP);
        auto node = !parent ? nullptr : copied ? Copy(*item.source) : LoadModel(SkinnedModel(item.objectMods, item.model));
        // Kept without a node, so an item with no placement or model is not retried every frame.
        auto& shown = state.shown.emplace_back(item, RE::NiPointer<RE::NiAVObject>{ item.source }, RE::BSTSmartPointer<RE::TBO_InstanceData>{ item.instance }, node);
        if (!node) continue;
        if (!copied) SwapMaterials(*node, *item.form);
        if (item.objectMods || item.instance) AttachMods(actor, *node, item.objectMods, item.instance, shown.handles);
        // The copy is scenery: no physics body of its own. Object mod parts bring theirs (a receiver, a magazine); under
        // the skeleton the engine adds them to the physics world, and freeing the copy then left a body on freed shapes
        // (crash entering power armor). Without a body the engine does not keep the world's decals off it either.
        RE::BSVisit::TraverseScenegraphObjects(node.get(), [](RE::NiAVObject* object) {
            object->collisionObject.reset();
            if (auto* geometry = object->IsGeometry())
                if (auto* lighting = netimmerse_cast<RE::BSLightingShaderProperty*>(geometry->properties[1].get())) game::KeepDecalsOff(*lighting);
            HoldParts(*object);
            return RE::BSVisitControl::kContinue;
        });
        Prepare(*node, item.cls);
        std::vector<rules::Part> parts;
        AddParts(*node, {}, *node, parts);
        auto weapon = rules::Bound(parts).value_or(rules::Sphere{});
        weapon = { weapon.centre * item.size, weapon.radius * item.size };
        // After the bound, so the bound does not change with the setting.
        if (!values.weaponFX) {
            RE::BSVisit::TraverseScenegraphObjects(node.get(), [](RE::NiAVObject* object) {
                auto* geometry = object->IsGeometry();
                if (object->IsParticleSystem() || object->IsLight() ||
                    (geometry && netimmerse_cast<const RE::BSEffectShaderProperty*>(geometry->properties[1].get())))
                    object->SetAppCulled(true);
                return RE::BSVisitControl::kContinue;
            });
        }
        const auto* slotRule = SlotRule(state.rule, item.slot);
        const auto label = item.itemRule ? std::string{ rules::kItemPrefix } + item.itemRule->place : std::string{ rules::Name(item.slot) };
        shown.hideWhen = placement->hideWhen | (item.rule ? item.rule->hideWhen : 0) | (state.rule ? state.rule->hideWhen : 0) |
                         (slotRule ? slotRule->hideWhen : 0) | (item.itemRule ? item.itemRule->hideWhen : 0);
        auto local = rules::Compose(*placement, item.rule, weapon, slotRule);
        local.lift *= item.size;
        const auto surface = rules::Settle(*placement, weapon, local,
            [&](auto&& visit) { WornPoints(root, *actor.GetBiped(false), *parent, visit); });
        if (placement->rest)
            spdlog::debug("{} on {}: worn surface {} -> {:.1f} {:.1f} {:.1f}, bound {:.1f} {:.1f} {:.1f} r {:.1f}", label, placement->bone,
                surface.value_or(-999.0F), local.translate.x, local.translate.y, local.translate.z, weapon.centre.x, weapon.centre.y, weapon.centre.z, weapon.radius);
        // It hangs from whichever end is higher on the standing actor.
        const rules::Vec3 length = local.along;
        const auto& world = parent->world.rotate;
        const float rise = length.x * world[0][2] + length.y * world[1][2] + length.z * world[2][2];
        const rules::Vec3 centre = local.translate + rules::Mul(local.rotate, weapon.centre);
        shown.rest = local;
        node->local.scale = item.size;
        shown.pivot = centre + length * ((rise >= 0 ? 0.8F : -0.8F) * weapon.radius);
        constexpr float kRadians = 3.14159265F / 180.0F;
        shown.strap = { .arm = centre - shown.pivot, .out = placement->rest ? placement->out : rules::Vec3{}, .max = placement->swing * kRadians };
        Pose(*node, local);
        // The engine finds a drawn weapon's parts (WeaponBolt, WeaponTrigger) and culled bones by name, first match in
        // the scenegraph, and a thigh or hip copy comes before the hand: the arrow cull and the bow string hit the copy.
        RE::BSVisit::TraverseScenegraphObjects(node.get(), [](RE::NiAVObject* object) {
            if (!object->name.empty()) object->name = RE::BSFixedString{ "B21Holster " + std::string{ object->name.c_str() } };
            return RE::BSVisitControl::kContinue;
        });
        node->name = RE::BSFixedString{ "B21Holster " + label };
        node->SetAppCulled(true);
        parent->AttachChild(node.get(), true);
        // Placed now, not on the engine's next update: the settings window pauses the game while the editor moves it.
        RE::NiUpdateData update{};
        node->UpdateDownwardPass(update, 0);
    }
    state.handBone.reset(RE::BSUtilities::GetObjectByName(&root, RE::BSFixedString{ "Weapon" }, true, false));
}

void Visit(RE::Actor& actor, std::unordered_set<RE::TESFormID>& seen)
{
    auto* root = actor.Get3D(false);
    const auto& biped = actor.GetBiped(false);
    if (!root || !biped || actor.IsDeleted()) return;
    auto& state = states[actor.GetFormID()];
    seen.insert(actor.GetFormID());
    if (state.root != root || state.generation != loaded.generation) {
        Clear(state);
        state = { .root = root, .rig = RigFor(*root), .rule = RuleFor(actor), .generation = loaded.generation };
    }
    if (!state.rig || (state.rule && state.rule->hide)) return;
    const bool dead = rules::Dead(actor.lifeState);
    if (dead && !values.corpses) {
        Clear(state);
        return;
    }

    std::size_t worn = 0;
    bool handWeapon = false;
    const auto items = Collect(actor, *biped, state.rule, dead, worn, handWeapon);
    if (worn != state.worn || !std::ranges::equal(items, state.shown, {}, {}, &Shown::item)) {
        state.worn = worn;
        Rebuild(state, actor, *root, items);
    }
    const auto now = std::chrono::steady_clock::now();
    const bool paused = RE::BSTimer::QGameDeltaTime() <= 0;
    const bool holstered = rules::Holstered(static_cast<std::uint8_t>(actor.weaponState), handWeapon, state.handBone && state.handBone->GetAppCulled());
    const auto* cell = actor.GetParentCell();
    if (const auto* location = actor.GetCurrentLocation(); location != state.location) {
        state.location = location;
        state.settlement = false;
        for (const auto* at = location; at && settlementKeyword && !state.settlement; at = at->parentLoc)
            state.settlement = at->HasKeyword(settlementKeyword, nullptr);
    }
    const auto* skin = actor.GetNPC() && actor.GetNPC()->formSkin ? actor.GetNPC()->formSkin : actor.GetVisualsRace() ? actor.GetVisualsRace()->formSkin : nullptr;
    const auto covered = [&](std::size_t n) {
        const auto* form = biped->object[n].parent.object;
        return form && form != skin && form->Is(RE::ENUM_FORM_ID::kARMO);
    };
    constexpr std::size_t kBody = 3, kTorsoArmor = 11;  // biped slots 33 and 41
    const bool unarmored = !covered(kBody) && !covered(kTorsoArmor) && !RE::PowerArmor::ActorInPowerArmor(actor);
    const auto doing = rules::Conditions(actor.IsInCombat(), actor.IsSneaking(), actor.IsSwimming(),
        static_cast<std::int32_t>(actor.DoGetSitSleepState()), cell && cell->IsInterior(), unarmored, state.settlement);
    const std::uint32_t everyone = (values.hideUnarmored ? rules::kUnarmored : 0) | (values.hideInSettlements ? rules::kSettlement : 0);
    // A body falling or ragdolling would kick the spring: its copies stay on their bones.
    const bool still = dead || actor.knockState != 0;
    for (auto& shown : state.shown) {
        if (!shown.node) continue;
        const bool allowed = !((shown.hideWhen | everyone) & doing);
        const bool show = (holstered || !shown.item.source) && allowed;
        if (shown.node->GetAppCulled() == show) shown.node->SetAppCulled(!show);
        if (show && values.sway && !still && !paused && shown.strap.max > 0) Swing(shown, Vec(actor.data.location), now);
        else if (!paused && shown.samples) shown.samples = 0, shown.sway = {}, Pose(*shown.node, shown.rest);
        // A shield hidden from the back stays on the arm.
        if (shown.item.hideSource && shown.source->GetAppCulled() != (holstered && allowed)) shown.source->SetAppCulled(holstered && allowed);
    }
}

// Copies a tri shape's vertices and triangles; false when it has no CPU copy to read.
bool ReadShape(RE::BSGeometry& geometry, mannequin::Shape& shape)
{
    const auto* tris = geometry.IsTriShape();
    const auto* drawn = static_cast<const RE::BSGraphics::TriShape*>(geometry.rendererData);
    const auto* vertices = drawn ? drawn->vertexBuffer : nullptr;
    const auto* indices = drawn ? drawn->indexBuffer : nullptr;
    auto desc = geometry.vertexDesc;
    const std::size_t stride = desc.GetSize();
    if (!tris || geometry.IsDynamicTriShape() || !vertices || !vertices->data || vertices->invalidCpuData || !indices || !indices->data ||
        indices->invalidCpuData || stride < 12 || vertices->dataSize < tris->numVertices * stride ||
        indices->dataSize < tris->numTriangles * 3 * sizeof(std::uint16_t))
        return false;
    const auto half = [](const std::uint8_t* at) {
        std::uint16_t value;
        std::memcpy(&value, at, sizeof(value));
        return DirectX::PackedVector::XMConvertHalfToFloat(value);
    };
    const bool full = desc.HasFlag(RE::BSGraphics::Vertex::VF_FULLPREC);
    const bool skinned = geometry.skinInstance && desc.HasFlag(RE::BSGraphics::Vertex::VF_SKINNED);
    const auto skinning = desc.GetAttributeOffset(RE::BSGraphics::Vertex::Attribute::VA_SKINNING);
    const auto* vertex = static_cast<const std::uint8_t*>(vertices->data);
    for (std::uint32_t n = 0; n < tris->numVertices; ++n, vertex += stride) {
        auto& point = shape.points.emplace_back();
        if (full) std::memcpy(&point, vertex, sizeof(point));
        else point = { half(vertex), half(vertex + 2), half(vertex + 4) };
        // Four half weights, then four bone indices; a rigid shape follows its one bone.
        auto& follow = shape.weights.emplace_back(mannequin::Shape::Weights{ .weight = { 1 } });
        if (!skinned || skinning + 12 > stride) continue;
        for (std::size_t k = 0; k < 4; ++k) {
            follow.weight[k] = half(vertex + skinning + k * 2);
            follow.bone[k] = vertex[skinning + 8 + k];
        }
    }
    const auto* index = static_cast<const std::uint16_t*>(indices->data);
    for (std::uint32_t n = 0; n < tris->numTriangles * 3; ++n) {
        if (index[n] >= tris->numVertices) return false;
        shape.triangles.push_back(index[n]);
    }
    return true;
}

// Every named node with its parent, the flattened ones included: a human skeleton keeps its bones only there.
void ReadBones(const RE::NiAVObject& object, int parent, std::vector<mannequin::Bone>& bones)
{
    const auto* node = const_cast<RE::NiAVObject&>(object).IsNode();
    if (!node) return;
    const int self = static_cast<int>(bones.size());
    bones.push_back({ .name = object.name.c_str(), .parent = parent, .local = FrameOf(object.local) });
    if (const auto* flat = netimmerse_cast<const RE::BSFlattenedBoneTree*>(&object)) {
        for (std::int32_t n = 0; n < flat->boneCount; ++n) {
            const auto& bone = flat->bone[n];
            const bool under = bone.parent >= 0 && bone.parent < n;
            bones.push_back({ .name = bone.name.c_str(), .parent = under ? self + 1 + bone.parent : self, .local = FrameOf(bone.local) });
        }
    }
    for (const auto& child : node->children)
        if (child) ReadBones(*child, self, bones);
}

void ReadBody(const char* path, mannequin::Body& body)
{
    const auto model = Model(path);
    if (!model) return;
    RE::BSVisit::TraverseScenegraphGeometries(model.get(), [&](RE::BSGeometry* geometry) {
        if (netimmerse_cast<const RE::BSEffectShaderProperty*>(geometry->properties[1].get())) return RE::BSVisitControl::kContinue;
        mannequin::Shape shape;
        if (!ReadShape(*geometry, shape)) return RE::BSVisitControl::kContinue;
        if (const auto* skin = reinterpret_cast<const game::SkinInstance*>(geometry->skinInstance.get())) {
            if (!skin->boneData || skin->boneData->data.size() != skin->bones.size()) return RE::BSVisitControl::kContinue;
            for (std::uint32_t n = 0; n < skin->bones.size(); ++n)
                shape.skin.push_back({ skin->bones[n] ? skin->bones[n]->name.c_str() : "", FrameOf(skin->boneData->data[n].transform) });
        } else {
            // A rigid part hangs from the skeleton bone it is under in its own file.
            Frame frame = FrameOf(geometry->local);
            const RE::NiAVObject* node = geometry->parent;
            for (; node && mannequin::FindBone(body, node->name.c_str()) < 0; node = node->parent) frame = Then(FrameOf(node->local), frame);
            if (!node) return RE::BSVisitControl::kContinue;
            shape.skin.push_back({ node->name.c_str(), frame });
        }
        body.shapes.push_back(std::move(shape));
        return RE::BSVisitControl::kContinue;
    });
}

// The races' skeletons, the player's first, then playable ones; one is looked at per pass until the rig's turns up.
std::vector<const RE::TESRace*> Races()
{
    std::vector<const RE::TESRace*> races;
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return races;
    for (const auto* race : data->GetFormArray<RE::TESRace>())
        if (race && race->formSkin) races.push_back(race);
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* own = player ? player->GetVisualsRace() : nullptr;
    constexpr std::int32_t kPlayable = 1;
    std::ranges::stable_sort(races, {}, [&](const RE::TESRace* race) { return race == own ? 0 : race->data.flags & kPlayable ? 1 : 2; });
    std::unordered_set<std::string> seen;
    std::erase_if(races, [&](const RE::TESRace* race) { return !seen.insert(rules::Lower(race->skeletonModel[0].GetModel())).second; });
    return races;
}

std::shared_ptr<const mannequin::Body> BodyOf(const RE::TESRace& race, RE::NiAVObject& skeleton)
{
    auto body = std::make_shared<mannequin::Body>();
    ReadBones(skeleton, -1, body->bones);
    for (const auto& addon : race.formSkin->modelArray)
        if (addon.armorAddon) ReadBody(addon.armorAddon->bipedModel[0].GetModel(), *body);
    if (const auto* face = race.faceRelatedData[0]; face && face->headParts)
        for (const auto* part : *face->headParts)
            if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kFace) ReadBody(part->GetModel(), *body);
    mannequin::Pose(*body);
    return body->posed.triangles.empty() ? nullptr : body;
}

// A built holster copy as a plain mesh, in its own space.
std::optional<mannequin::Weapon> Captured(const Shown& shown)
{
    if (!shown.node) return std::nullopt;
    mannequin::Weapon weapon;
    const auto toRoot = [&](const RE::NiAVObject* node) -> std::optional<Frame> {
        Frame frame;
        for (; node && node != shown.node.get(); node = node->parent) frame = Then(FrameOf(node->local), frame);
        return node ? std::optional{ frame } : std::nullopt;
    };
    const auto visit = [&](auto&& self, RE::NiAVObject& object) -> void {
        if (auto* geometry = object.IsGeometry(); geometry && !netimmerse_cast<const RE::BSEffectShaderProperty*>(geometry->properties[1].get())) {
            mannequin::Shape shape;
            std::vector<std::optional<Frame>> follow;
            const auto* skin = reinterpret_cast<const game::SkinInstance*>(geometry->skinInstance.get());
            if (!skin) {
                follow.push_back(toRoot(geometry));
            } else if (skin->boneData && skin->boneData->data.size() == skin->bones.size()) {
                for (std::uint32_t n = 0; n < skin->bones.size(); ++n) {
                    auto frame = toRoot(skin->bones[n]);
                    if (frame) frame = Then(*frame, FrameOf(skin->boneData->data[n].transform));
                    follow.push_back(frame);
                }
            }
            if (!follow.empty() && ReadShape(*geometry, shape)) {
                const auto base = static_cast<std::uint32_t>(weapon.mesh.points.size());
                for (std::size_t n = 0; n < shape.points.size(); ++n) {
                    // A weapon's parts move as wholes: the heaviest bone will do.
                    const auto& [bone, weight] = shape.weights[n];
                    const auto k = static_cast<std::size_t>(std::ranges::max_element(weight) - weight.begin());
                    const auto& frame = bone[k] < follow.size() ? follow[bone[k]] : follow.front();
                    weapon.mesh.points.push_back(frame ? Apply(*frame, shape.points[n]) : shape.points[n]);
                }
                for (const auto index : shape.triangles) weapon.mesh.triangles.push_back(base + index);
            }
        }
        if (auto* node = object.IsNode())
            for (const auto& child : node->children)
                if (child && !child->GetAppCulled()) self(self, *child);
    };
    visit(visit, *shown.node);
    if (weapon.mesh.triangles.empty()) return std::nullopt;
    mannequin::AddNormals(weapon.mesh);
    std::vector<rules::Part> parts;
    AddParts(*shown.node, {}, *shown.node, parts);
    weapon.bound = rules::Bound(parts).value_or(rules::Sphere{});
    if (shown.item.rule) weapon.rule = *shown.item.rule;
    const float size = shown.item.size;
    for (auto& point : weapon.mesh.points) point = point * size;
    weapon.bound = { weapon.bound.centre * size, weapon.bound.radius * size };
    weapon.rule.lift *= size;
    return weapon;
}

// Fills what the placement editor draws while its page asks for it.
void Stage()
{
    std::string rig;
    {
        const std::scoped_lock lock{ editMutex };
        if (std::chrono::steady_clock::now() - stageAsked > std::chrono::seconds{ 1 }) return;
        rig = stageRig;
    }
    static std::vector<const RE::TESRace*> races = Races();
    static std::size_t next = 0;
    static std::string looking;
    if (looking != rig) looking = rig, next = 0;
    const auto found = [&] {
        const std::scoped_lock lock{ editMutex };
        return bodies.contains(rig);
    }();
    if (!found) {
        std::shared_ptr<const mannequin::Body> body;
        if (next < races.size()) {
            const auto& race = *races[next++];
            const auto skeleton = Model(race.skeletonModel[0].GetModel());
            const auto* fits = skeleton ? RigFor(*skeleton) : nullptr;
            if (fits && fits->name == rig) body = BodyOf(race, *skeleton);
            if (body) spdlog::info("placement editor: {} uses {}, {} bones, {} triangles", rig, race.GetFormEditorID(), body->bones.size(), body->posed.triangles.size() / 3);
            else if (next < races.size()) return;
        }
        if (!body) spdlog::info("placement editor: no body for {} among {} skeletons", rig, races.size());
        const std::scoped_lock lock{ editMutex };
        bodies[rig] = std::move(body);
    }

    // The player's weapons before anyone else's, read again only when they change.
    std::vector<const Shown*> models;
    const auto add = [&](const ActorState& state) {
        for (const auto& shown : state.shown) {
            if (!shown.node) continue;
            const bool known = std::ranges::any_of(models, [&](const Shown* m) {
                return shown.item.itemRule || m->item.itemRule ? shown.item.itemRule == m->item.itemRule : shown.item.cls == m->item.cls;
            });
            if (!known) models.push_back(&shown);
        }
    };
    constexpr RE::TESFormID kPlayerRef = 0x14;
    if (const auto it = states.find(kPlayerRef); it != states.end()) add(it->second);
    for (const auto& [id, state] : states)
        if (id != kPlayerRef) add(state);
    static std::vector<Item> read;
    if (std::ranges::equal(models, read, {}, [](const Shown* shown) { return shown->item; })) return;
    read.clear();
    auto weapons = std::make_shared<mannequin::Weapons>();
    for (const auto* shown : models) {
        read.push_back(shown->item);
        auto weapon = Captured(*shown);
        if (!weapon) continue;
        if (shown->item.itemRule) weapons->items[std::string{ rules::kItemPrefix } + shown->item.itemRule->place] = std::move(*weapon);
        else weapons->classes[shown->item.cls] = std::move(*weapon);
    }
    const std::scoped_lock lock{ editMutex };
    stageWeapons = std::move(weapons);
}

void Tick()
{
    static std::uint32_t frame = 0;
    // Even listing a folder can take half a second while the disk is busy, so the frame does not wait for it.
    static auto& check = *new std::future<decltype(loaded.stamp)>;  // never destroyed: at exit its destructor would wait for a killed thread
    if (check.valid() && check.wait_for(std::chrono::seconds(0)) == std::future_status::ready && check.get() != loaded.stamp) LoadCatalog();
    if (frame++ % 60 == 0) {
        const bool fx = values.weaponFX;
        values = settings::Load();
        if (values.weaponFX != fx) ++loaded.generation;
        static std::uint64_t seen = 0;
        if (const auto now = fusionframework::config::Revision(); !check.valid() && std::exchange(seen, now) != now)
            check = std::async(std::launch::async, Stamp);
    }
    // Editor edits, at most ten times a second: each one rebuilds every actor's copies.
    static auto applied = std::chrono::steady_clock::now();
    if (const auto now = std::chrono::steady_clock::now(); now - applied > std::chrono::milliseconds{ 100 }) {
        applied = now;
        std::vector<editor::Entry> edits;
        bool reload = false;
        {
            const std::scoped_lock lock{ editMutex };
            edits.swap(pending);
            reload = std::exchange(revert, false);
        }
        if (reload) {
            LoadCatalog();
        } else if (!edits.empty()) {
            for (const auto& entry : edits)
                for (auto& rig : loaded.catalog.rigs)
                    if (rig.name == entry.rig) rig.placements[entry.key] = entry.placement;
            ++loaded.generation;
        }
    }
    auto* ui = RE::UI::GetSingleton();
    auto* player = RE::PlayerCharacter::GetSingleton();
    // 3D is being built and torn down on other threads behind a loading screen.
    if (!ui || !player || fusionui::fo4::menurefs::IsOpen("LoadingMenu")) return;

    std::unordered_set<RE::TESFormID> seen;
    if (values.enabled) {
        Visit(*player, seen);
        if (auto* lists = values.npcs ? RE::ProcessLists::GetSingleton() : nullptr) {
            for (const auto& handle : lists->highActorHandles)
                if (const auto actor = handle.get()) Visit(*actor, seen);
        }
    }
    std::erase_if(states, [&](auto& entry) {
        if (seen.contains(entry.first)) return false;
        Clear(entry.second);
        return true;
    });
    Stage();
}
}  // namespace

void Install()
{
    pistolKeyword = fusionframework::forms::LookupForm<RE::BGSKeyword>(0x04A0A0, "Fallout4.esm");
    heavyKeyword = fusionframework::forms::LookupForm<RE::BGSKeyword>(0x04A0A3, "Fallout4.esm");
    settlementKeyword = fusionframework::forms::LookupForm<RE::BGSKeyword>(0x083C9A, "Fallout4.esm");  // LocTypeWorkshopSettlement
    if (!settlementKeyword) spdlog::warn("LocTypeWorkshopSettlement not found: the settlement condition never holds");
    values = settings::Load();
    LoadCatalog();
    // One pass per frame: a tick is queued again as soon as the last one ran.
    fusionframework::task::Every(std::chrono::milliseconds{ 4 }, {}, Tick);
}

namespace editor {
std::vector<Entry> Entries()
{
    const std::scoped_lock lock{ editMutex };
    return entries;
}

void Preview(const Entry& entry)
{
    const std::scoped_lock lock{ editMutex };
    Upsert(entries, entry);
    Upsert(pending, entry);
    Upsert(edited, entry);
}

std::string Save()
{
    std::vector<Entry> saving;
    {
        const std::scoped_lock lock{ editMutex };
        saving = edited;
    }
    if (saving.empty()) return i18n::Text("Nothing to save.");
    std::map<std::string, std::vector<const Entry*>> files;
    for (const auto& entry : saving)
        files[std::ranges::contains(kOwnPlacements, entry.plugin) ? entry.plugin : std::string{ kUserEdits }].push_back(&entry);
    std::string report;
    std::vector<Entry> saved;
    for (const auto& [plugin, list] : files) {
        const auto path = Folder() / plugin;
        try {
            nlohmann::ordered_json document = nlohmann::ordered_json::object();
            if (std::ifstream in{ path }; in) document = nlohmann::ordered_json::parse(in);
            for (const auto* entry : list) rules::Write(document, entry->rig, entry->marker, entry->key, entry->placement);
            // Written beside the catalog and swapped in only once complete, so a failed write leaves the original.
            auto staged = path;
            staged += L".tmp";
            {
                std::ofstream out{ staged, std::ios::binary | std::ios::trunc };
                out << rules::Format(document);
                out.close();
                if (!out) throw std::runtime_error("write failed");
            }
            std::filesystem::rename(staged, path);
            for (const auto* entry : list) saved.push_back(*entry);
            report += i18n::Format("Saved {} to {}. ", list.size(), plugin);
        } catch (const std::exception& error) {
            spdlog::error("placement editor: {}: {}", path.string(), error.what());
            report += i18n::Format("{} not saved: {}. ", plugin, error.what());
        }
    }
    const std::scoped_lock lock{ editMutex };
    // An edit made while the file was written stays unsaved.
    std::erase_if(edited, [&](const Entry& entry) {
        return std::ranges::any_of(saved, [&](const Entry& s) { return Same(s, entry) && s.placement == entry.placement; });
    });
    return report;
}

void Revert()
{
    const std::scoped_lock lock{ editMutex };
    edited.clear();
    pending.clear();
    revert = true;
}

Staging Stage(const std::string& rig)
{
    const std::scoped_lock lock{ editMutex };
    stageRig = rig;
    stageAsked = std::chrono::steady_clock::now();
    const auto it = bodies.find(rig);
    return { .body = it != bodies.end() ? it->second : nullptr, .missing = it != bodies.end() && !it->second, .weapons = stageWeapons };
}

bool Dirty()
{
    const std::scoped_lock lock{ editMutex };
    return !edited.empty();
}
}  // namespace editor

}  // namespace b21hs::holsters
