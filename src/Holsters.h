#pragma once

#include "HolsterRules.h"
#include "Mannequin.h"

namespace b21hs::holsters {

// Loads the placement catalog and starts the per-frame pass. Call at kGameDataReady.
void Install();

// The placement editor on the settings page. Any thread.
namespace editor {
struct Entry {
    std::string rig, marker, key;
    std::string plugin;  // the catalog file the entry came from, "<plugin>.json"
    rules::Placement placement;
};

// The loaded placements with the unsaved edits on them, in catalog order.
std::vector<Entry> Entries();
// Shows `entry` on every actor within a few frames; nothing is written until Save.
void Preview(const Entry& entry);
// Writes the edited entries into Holsters' own files they came from, and another mod's into UserEdits.json; returns
// what it did, for the page.
std::string Save();
// Drops the unsaved edits.
void Revert();
bool Dirty();
// What the editor draws `rig` with. Asking keeps it coming: the game thread loads the body over a few frames and reads
// the weapons of the actors nearby.
struct Staging {
    std::shared_ptr<const mannequin::Body> body;  // null while it loads
    bool missing{};                               // no loaded race has this skeleton
    std::shared_ptr<const mannequin::Weapons> weapons;
};
Staging Stage(const std::string& rig);
}  // namespace editor

}  // namespace b21hs::holsters
