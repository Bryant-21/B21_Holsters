# Holsters

Weapons you aren't holding show on your body in Fallout 4: long guns and big melee weapons on the back, pistols on the
thigh, one-handed melee at the hip, knives at the small of the back. NPCs wear theirs too.

Holsters is an F4SE plugin (`B21_Holsters.dll`). It has no `.esp`, so it takes no load order slot. It adds no meshes and
doesn't replace the skeleton.

## Requirements

- Fallout 4 Old Gen 1.10.163, Next Gen 1.10.984 or the latest Anniversary Edition (1.11.x).
- F4SE and Address Library, for your version of the game.
- [Fusion Framework](https://github.com/Bryant-21/fusion-framework-fo4) 4.1.0 or later. Without it Holsters does nothing and
  says what to install.

Fusion HUD isn't needed and adds nothing to this mod. No DLC is needed.

## Install

Install it with your mod manager like any other F4SE plugin. You can add it in the middle of a playthrough.

## What you see

- **The weapon you have equipped** sits in its holster while it's put away, and changes places with the one in your hand
  when you draw it.
- **Your other favorited weapons** fill the free holsters: two on the back, two on the thighs, two at the hips and a knife
  sheath. Each keeps its place when you switch. With all the holsters of a kind taken, the rest don't show.
- **Your equipped grenade or mine** rides on the front of the belt.
- **Your first four favorited aid items** (stimpaks, chems, food, Nuka-Cola) ride in pouches on the back of the belt, in
  quick-key order. Favorite the ones you want to see. Other favorited items (ammo, holotapes, junk, unworn armor) share them.
- **Corpses** show what is still in their inventory: the weapon dropped on death and anything you loot leaves the body.
- **NPCs and companions** wear the weapon they have equipped, and the others they carry in their free holsters.
- It's the real weapon, with its mods.
- Weapons rest on what is worn: a vault suit, combat armor, a backpack or power armor. Nothing has to be set up per outfit.
- They sway a little as you run, jump and land. Grenades, bottles, stimpaks and the rest of the belt hang and swing freely.
- People, ghouls, synths, power armor, super mutants and behemoths have holsters.

Back weapons hide while you sit or sleep, the others while you sleep.

## What it can't do

- First person shows no holsters.
- Fist weapons aren't shown, nor NPCs' grenades and aid items. Miniguns, Fat Men and missile launchers are, if you turn on Heavy guns.
- Weapons only. There are no holster or strap models.
- Very long or odd-shaped weapons can stick out or touch a wide pack.
- A backpack moves the weapons on the back, not the ones at the hips. A low pack can cover the knife.

## Settings

In game: pause menu, MOD SETTINGS, Fusion, Holsters and Favorites. The file is `Data/F4SE/Plugins/B21_Holsters.toml`. Changes in the menu apply within a
second.

* Show holstered weapons (`bEnabled = true`)
* On NPCs (`bNPCs = true`)
* NPCs' carried weapons (`bNPCCarried = true`) - Weapons an NPC carries but hasn't equipped show too.
* Heavy guns (`bHeavyGuns = false`) - Miniguns, Fat Men and missile launchers. They are large and clip into the body.
* Pistols (`bPistols = true`), Rifles (`bRifles = true`), One-handed melee (`bOneHandMelee = true`) - Swords, axes and
  maces. Two-handed melee (`bTwoHandMelee = true`) - Two-handed swords, hammers and staves. Knives (`bKnives = true`),
  Bows (`bBows = true`) - A class turned off shows nowhere and leaves its holster to the next weapon.
* Quiver with a bow (`bQuiver = true`) - For mods that add bows and an arrow model with a quiver.
* Sheathed shield on the back (`bShieldOnBack = true`) - For mods that add shields.
* Favorited weapons (`bFavorites = true`) - Your other favorited weapons show in the free holsters.
* Equipped grenade (`bGrenade = true`)
* Favorited aid items (`bAid = true`) - Your first four favorited meds, food and drinks show in the belt pouches.
* Other favorited items (`bOtherFavorites = true`) - Your other favorited items share the four belt pouches with aid
  items, in quick-key order.
* Belt item size (`iBeltItemSize = 75`) - How big the grenade, meds, food and other items on the belt show, in percent of
  their real size, from 25 to 100. Weapons in holsters keep their size.
* Sway while moving (`bSway = true`)
* Weapon effects (`bWeaponFX = true`) - Glows, sight dots, glass and particles on holstered weapons.
* On corpses (`bCorpses = true`)
* Hide without body armor (`bHideUnarmored = false`) - Nothing shows on anyone with nothing worn on the body: no outfit, no
  chest armor. Power armor counts as armor.
* Hide in settlements (`bHideInSettlements = false`) - Nothing shows on anyone in a settlement.

### Moving the holsters

Open **Placement editor** on the same settings page and turn on **Edit placements**. It shows a body with a weapon in each holster.

1. Pick a body in the first list: human, powerarmor, supermutant and so on.
2. Click a weapon, or pick its holster in the second list. The grenade is `Item.Grenade`, the pouches `Item.Pouch1` to
   `Item.Pouch4`.
3. Drag the weapon to move it. Drag an arrow to move it one way, or a ring to turn it.
4. Drag beside the body to look around it, right-drag to slide the view, scroll to zoom.
5. **Undo drag** takes back the last drag. **Save** writes your changes to the placement file, or to `UserEdits.json` beside it
   when the file is another mod's. **Revert** goes back to what the file says.

The sliders below the body do the same and work with a controller. Everyone around you changes as you drag.

Updating the mod replaces its placement files, so keep a copy of `Data/F4SE/Plugins/B21_Holsters/Placements` if you changed
them.

## Compatibility

- **Other mods that show holstered weapons**, such as Classic Holstered Weapons or Visible Weapons: use one or the other.
  They share no files and the game should run with both, but you would see each weapon twice. We haven't tested them together.
- **Weapon mods** work without a patch. One that hangs wrong can be fixed with a small text file, see below.
- **Armor, clothing and backpack mods** work without a patch.
- **Skeleton mods** work as long as they keep the game's own bones.
- Custom races work when they use one of the game's human, power armor or super mutant skeletons.

## Uninstalling

Remove the mod. It saves nothing in your save game.

## Languages

English, French, German, Italian, Spanish, Latin American Spanish, Polish, Brazilian Portuguese, Russian, Japanese,
Korean, Traditional Chinese and Simplified Chinese. They follow Fusion Framework's language.

## For mod authors

[Placing weapons and items](docs/placing-weapons.md): pick the holster for your weapon, turn it the right way round, hide
it, put any item on the body, or support your own skeleton. It takes one text file and no plugin.

## Building from source

Needs Visual Studio with C++23 and [xmake](https://xmake.io). Clone with submodules, then:

```
xmake f -p windows -a x64 -m releasedbg -y
xmake build B21_Holsters
```

The DLL, its config, the placements and the translation tables are staged in `F4SE/Plugins`.

How AI tools were used: [AI_CONTRIBUTIONS.md](AI_CONTRIBUTIONS.md).

## License

Copyright (C) 2026 Bryant21

Holsters is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version
(`GPL-3.0-or-later`). See [LICENSE](LICENSE).
