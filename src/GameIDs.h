#pragma once
// Engine layouts and Address Library ids CommonLibF4 does not have.

namespace b21hs::game {

// BSSkin::BoundTransform, BSSkin::BoneData and BSSkin::Instance.
struct SkinBoundTransform {
    RE::NiBound bound;
    RE::NiTransform transform;  // skin space -> the bone's space
};
static_assert(sizeof(SkinBoundTransform) == 0x50);

struct SkinBoneData {
    std::byte niObject[0x10];
    RE::BSTArray<SkinBoundTransform> data;  // 10
};

struct SkinInstance {
    std::byte niObject[0x10];
    RE::BSTArray<const RE::NiAVObject*> bones;        // 10
    RE::BSTArray<const RE::NiTransform*> transforms;  // 28, one per bone: its world transform
    SkinBoneData* boneData;                           // 40
};
static_assert(offsetof(SkinInstance, boneData) == 0x40);

inline constexpr REL::VariantID kLoadAndAttach3D{ 1578610, 2189024 };  // BGSObjectInstanceExtra::
inline constexpr REL::VariantID kHandleListClear{ 826837, 2194429 };    // BSModelDB::HandleListHead::Clear
inline constexpr REL::VariantID kApplyMaterialSwap{ 708895, 2189271 };  // BGSModelMaterialSwap::Apply

// Loads the object mods' parts onto `root`, a copy of the base model; `handles` then keeps their models loaded.
inline void LoadAndAttach3D(RE::BGSObjectInstanceExtra& mods, RE::NiNode& root, RE::BSModelDB::DBTraits::ArgsType& args, RE::TESObjectREFR& owner,
    RE::BSModelDB::HandelListHead& handles, RE::TBO_InstanceData* data)
{
    using func_t = void (*)(RE::BGSObjectInstanceExtra*, RE::NiNode*, RE::BSModelDB::DBTraits::ArgsType*, RE::TESObjectREFR*,
        RE::BSModelDB::HandelListHead*, bool firstPerson, RE::TBO_InstanceData*, bool);
    static const REL::Relocation<func_t> func{ kLoadAndAttach3D };
    func(&mods, &root, &args, &owner, &handles, false, data, false);
}

inline void Clear(RE::BSModelDB::HandelListHead& handles)
{
    static const REL::Relocation<void (*)(RE::BSModelDB::HandelListHead*)> func{ kHandleListClear };
    func(&handles);
}

// Puts a form's own material swap on a copy of its model; the engine does this for each reference it loads.
inline void ApplyMaterialSwap(RE::NiAVObject& model, const RE::BGSModelMaterialSwap& swap)
{
    static const REL::Relocation<void (*)(RE::NiAVObject*, const RE::BGSMaterialSwap*, float, float, void*)> func{ kApplyMaterialSwap };
    func(&model, swap.swapForm, swap.colorRemappingIndex, std::numeric_limits<float>::max(), nullptr);
}

// The game's decals draw on every surface whose value here is 0. It sets 1 on objects with a moving physics body, so the
// rust and dirt of the wall behind them stays off them. CommonLib has the member two bytes further on, as a 32-bit one.
inline void KeepDecalsOff(RE::BSLightingShaderProperty& property)
{
    *reinterpret_cast<std::uint16_t*>(reinterpret_cast<std::byte*>(&property) + 0xE2) = 1;
}

}  // namespace b21hs::game
