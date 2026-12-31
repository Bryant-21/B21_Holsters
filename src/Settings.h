#pragma once

namespace b21hs::settings {

struct Values {
    bool enabled{ true };
    bool npcs{ true };
    bool npcCarried{ true };
    bool heavyGuns{};
    bool pistols{ true };
    bool rifles{ true };
    bool oneHandMelee{ true };
    bool twoHandMelee{ true };
    bool knives{ true };
    bool bows{ true };
    bool quiver{ true };
    bool shieldOnBack{ true };
    bool favorites{ true };
    bool grenade{ true };
    bool aid{ true };
    bool otherFavorites{ true };
    int beltItemSize{ 75 };  // percent
    bool sway{ true };
    bool weaponFX{ true };
    bool corpses{ true };
    bool hideUnarmored{};
    bool hideInSettlements{};
};

// [Holsters] from Data/F4SE/Plugins/B21_Holsters.toml, written from the shipped defaults when missing. Any thread.
Values Load();

// Holsters under MOD SETTINGS > Fusion. Call at plugin load.
void RegisterPage();

}  // namespace b21hs::settings
