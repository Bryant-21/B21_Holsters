# Placing weapons and items

Holsters decides where a weapon goes by its type. If yours hangs in the wrong place, points the wrong way or shouldn't show at
all, you can say so in a small text file. The same file can put any item on the body, such as a canteen on the belt. You need
no script and no code.

## Your first file: move a weapon to another holster

Say your mod `MySword.esp` adds a long sword, and Holsters hangs it at the hip. You want it on the back.

1. Find the weapon's FormID in FO4Edit and drop its first two characters. `02000800` becomes `000800`. If it starts with `FE`,
   keep only the last three characters and put `000` in front: `FE001800` becomes `000800`.
2. Make a text file with this in it:

```json
{
  "weapons": {
    "000800:MySword.esp": { "class": "TwoHand" }
  }
}
```

3. Save it as `Data\F4SE\Plugins\B21_Holsters\Placements\MySword.esp.json`. The name is your plugin's full file name plus
   `.json`. Check that Windows didn't name it `MySword.esp.json.txt`.
4. Start the game, equip the sword and put it away. It's on your back.

You can leave the game running while you edit. After you save the file, open MOD SETTINGS, Fusion Setup, Backups and press **Reload settings**:
Holsters reads the folder again.

A file only counts while the plugin it's named after is active. To fix a weapon from somebody else's mod, name the file after that
mod's plugin. If the mod already ships a file, name yours after a plugin that loads later.

## Classes and holsters

`class` picks the holster:

| Class | Goes to | Used by default for |
|---|---|---|
| `Pistol` | right thigh, then left thigh | guns with the game's pistol keyword (`WeaponTypePistol`) |
| `Rifle` | back | other guns |
| `Heavy` | back, and only while the player has Heavy guns turned on | guns with the game's heavy gun keyword (`WeaponTypeHeavyGun`) |
| `Sword`, `Axe`, `Mace` | left hip, then right hip | one-handed melee |
| `Dagger` | small of the back | daggers |
| `TwoHand` | back | two-handed melee |
| `Bow`, `Staff` | back | bows, staffs |

Fists, grenades and mines have no holster unless you give them a class.

Instead of one weapon you can name a keyword, and every weapon that has it follows the rule:

```json
{
  "weapons": {
    "kw:MyMod_ShortBlade": { "class": "Dagger" }
  }
}
```

A rule for the weapon itself wins over one for a keyword.

## Turning and moving one weapon

| Field | What it does |
|---|---|
| `class` | The holster, from the table above. Default: by weapon type. |
| `rot` | `[x, y, z]`, degrees. Turns the weapon about itself. Default `[0, 0, 0]`. |
| `pos` | `[x, y, z]`, game units. Moves it. Default `[0, 0, 0]`. |
| `hide` | `true` never shows it. Default `false`. |
| `hideWhen` | Hides it while the wearer does one of these: `"combat"`, `"sneaking"`, `"swimming"`, `"sitting"`, `"sleeping"`, `"interior"`, `"unarmored"`, `"settlement"`. Default: what the holster says. |

`"unarmored"` holds while nothing is worn on the body (biped slot 33) or as torso armor (slot 41); power armor counts as armor.
`"settlement"` holds while the wearer's location, or one it lies in, has the keyword `LocTypeWorkshopSettlement`. The settings
`bHideUnarmored` and `bHideInSettlements` add them to every holster and item of everyone.

Holsters expects a weapon model to run along its own Y axis from the grip to the muzzle or tip, with Z up. A blade's flat sides
face up and down Z, and its edge is on the -X side. A model built another way hangs crosswise or edge-on: turn it with `rot`. In `pos`, Y is along the weapon and Z is toward its top.

```json
{
  "weapons": {
    "000801:MySword.esp": { "class": "TwoHand", "rot": [0, 0, 90], "pos": [0, 5, 0], "hideWhen": ["sitting", "sneaking"] }
  }
}
```

## NPCs and races

Rules under `actors` are for one NPC or a whole race. An NPC's own rule wins over its race's.

```json
{
  "actors": {
    "000900:MySword.esp": { "hide": true },
    "000901:MySword.esp": {
      "hideWhen": ["combat"],
      "slots": { "BackA": { "pos": [0, -2, 0] }, "Knife": { "hide": true } }
    }
  }
}
```

The first never shows holsters. The second hides them in combat, moves the back holster and has no knife. `slots` takes
`pos`, `rot`, `hide` and `hideWhen`, and the holster names `BackA`, `BackB`, `ThighR`, `ThighL`, `HipL`, `HipR`, `Knife`, `Quiver` and
`ShieldBack`. Use the NPC's base FormID, not the one you see when you click on it in the console.

## Any item on the body

Two parts: where it goes, and what goes there. This puts a canteen on the belt while the wearer carries water:

```json
{
  "rigs": [
    { "name": "human", "marker": "PipboyBone", "placements": {
      "Item.Canteen": { "bone": "Pelvis", "pos": [4, -8, 12], "rot": [0, 0, 90], "out": [0, -1, 0], "fit": 0, "rest": 1, "swing": 3 }
    } }
  ],
  "items": {
    "kw:ObjectTypeWater": { "place": "Canteen" }
  }
}
```

| Item field | What it does |
|---|---|
| `place` | The placement it goes to: `Canteen` means `Item.Canteen`. Required. |
| `count` | How many must be carried. Default 1. |
| `always` | `true` shows it without being carried, for a static or a prop. It needs a FormID, not a keyword. Default `false`. |
| `actors` | A list of NPCs or races that show it, such as `["000901:MySword.esp"]`. Default: everybody. |
| `hideWhen` | As above. |

Any record with a model works. Worn items don't count as carried, and one place shows one item. The player and NPCs both show it.
The body you name in `rigs` needs the placement: add it to `powerarmor` too if it should show there.

Our own file has five more places on `human`, `powerarmor` and `supermutant`: `Item.Grenade` holds the player's equipped
grenade or mine, and `Item.Pouch1` to `Item.Pouch4` hold the player's first four favorited aid items (and, with
`bOtherFavorites`, any other favorited item with a model that is not a weapon or worn). Give another body
those places and they show there too. Don't name them in `items`: they are filled by the settings, not by rules.
What goes there is turned by its shape: a bottle stands up, and a flat thing lies against the body with its top side out. Give
these places a `rot` whose Y axis points up and whose Z axis points away from the body.

## Placements

A placement says where a holster is on one kind of body. You can change ours or add `Item.` places.

The bodies in our file are `powerarmor`, `skyrim`, `human`, `supermutant`, `fo4supermutant` and `behemoth`. Copy `name` and `marker`
exactly as they are in `Fallout4.esm.json`. Only the placements you name are changed. A placement you name is replaced whole, so
copy all its fields.

| Field | What it does |
|---|---|
| `bone` | The bone it hangs from. Required. |
| `pos`, `rot` | Where it sits in that bone's space, and how it's turned. Default `[0, 0, 0]`. |
| `out` | The direction away from the body, in the bone's space. Needed for `rest`. |
| `fit` | Places the weapon by its size instead of by its grip. 0 centers it, -1 hangs it by the grip end. Left out: the grip is at `pos`. |
| `rest` | Lies it on what is worn, this far off. Left out: it stays at `pos`. |
| `reach` | Half the width of the strip of body it rests on. Default 3. |
| `limit` | Anything worn further out than this is ignored, such as an arm beside the thigh. Default 12. Our back holsters use 40, for backpacks. |
| `lean` | How far it may tip, in degrees, to lie along a curved back instead of touching it at one point. Needs `rest`. Default 0. Our back holsters use 15. A holster you turned toward or away from the body yourself keeps your angle. |
| `swing` | How far it sways, in degrees. Default 0. A weapon rocks a little on its strap. An item hangs free from its top, up to this angle. |
| `hideWhen` | As above. |

A placement's name is a holster (`ThighR`) or a holster and a class (`BackA.Bow`), which wins for that class. `BackPair` is where
the first back weapon goes while a second one is there too.

The easiest way to get the numbers is in game: MOD SETTINGS, Fusion, Holsters and Favorites, Placement editor, **Edit placements**. Drag the weapon where you want it
and press **Save**. It never writes into your file: your placements go into `UserEdits.json` in the same folder, which loads
after every plugin's file, so copy the numbers from there into yours. It can move a placement but not add one, so put yours in
your file first with rough numbers.

### Your own skeleton

Add a body with a `name` of your own and a `marker`: a bone that only your skeleton has. Bodies are tried in load order, ours
first, and the first whose marker is on the skeleton is used. A skeleton with `PipboyBone` is always taken as `human`.

## When it doesn't work

Look in `Documents\My Games\Fallout4\F4SE\B21_Holsters.log`.

| What you see | Why |
|---|---|
| Nothing changes | The file's name isn't your plugin's name plus `.json`, or the plugin isn't active. The log has a line `placements: … weapon rules` after each read: the number should go up. |
| `bad weapon …`, `bad actor …`, `bad item …` | That entry has a misspelled class, condition or holster, or a `pos` / `rot` without three numbers. The other entries still work. |
| `bad placement …` | No `bone`, or an unknown holster or class in the name. |
| `MySword.esp.json is not a valid JSON object` in `FusionFramework.log`, in the same folder | A comma, quote or bracket is missing. |
| The rule counts but the weapon hasn't moved | Another file names the same weapon and loads later, or the FormID is wrong. |
| The weapon never shows | It has no model, it's a heavy gun with Heavy guns off, or all its holsters are taken. On you, a weapon you haven't equipped must be a favorite. |
