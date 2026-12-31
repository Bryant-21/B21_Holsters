#include "pch.h"
#include "Settings.h"
#include "UiText.h"

#include "EditorPanel.h"

#include "fusionframework/Config.h"
#include "fusionframework/PluginToml.h"
#include "fusionui/FusionUI.h"
#include "fusionui/Settings.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace b21hs::settings {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
namespace icon = fusionui::modern::icon;
using fusionframework::config::Document;

constexpr unsigned char kShipped[] = {
#include "B21_Holsters.toml.h"
};
const std::string_view kShippedText{ reinterpret_cast<const char*>(kShipped), sizeof(kShipped) };
constexpr auto kTable = "Holsters";
constexpr auto kEditorId = "@editor";

fusionframework::config::Store& Store()
{
    static fusionframework::config::Store store{ fusionframework::config::PluginTomlPath("B21_Holsters"), kShippedText };
    return store;
}

constexpr int kSmallest = 25;
int BeltItemSize(const Document& document, int fallback)
{
    return static_cast<int>(std::clamp<std::int64_t>(document.GetInt(kTable, "iBeltItemSize", fallback), kSmallest, 100));
}

struct Row {
    const char* key;
    bool fallback;
    std::string label, help;
    int percent{};  // set: a size slider with this default, not a switch
};
struct Group {
    std::string title;  // empty: rows straight under the category title
    std::vector<Row> rows;
};
struct Category {
    const char* id;
    std::string title, summary;
    const char* glyph;
    std::vector<Group> groups;
};

// Built per call, so a language change shows at once.
std::vector<Category> Categories()
{
    const Values d;
    return {
        { "@general", i18n::Text("General"), i18n::Text("Who shows holstered weapons, and when"), icon::People,
          { { {}, { { "bEnabled", d.enabled, i18n::Text("Show holstered weapons"),
                      i18n::Text("Show holstered weapons on the body in third person.") } } },
            { i18n::Text("People"),
              { { "bNPCs", d.npcs, i18n::Text("On NPCs"), i18n::Text("Show holstered weapons on NPCs too.") },
                { "bNPCCarried", d.npcCarried, i18n::Text("NPCs' carried weapons"),
                  i18n::Text("Weapons an NPC carries but has not equipped ride in its free holsters.") },
                { "bCorpses", d.corpses, i18n::Text("On corpses"), i18n::Text("A body shows only what is still in its inventory.") } } },
            { i18n::Text("Hiding"),
              { { "bHideUnarmored", d.hideUnarmored, i18n::Text("Hide without body armor"),
                  i18n::Text("Holstered weapons and items hide on anyone with nothing worn on the body: no outfit, no chest armor. Power armor counts as armor.") },
                { "bHideInSettlements", d.hideInSettlements, i18n::Text("Hide in settlements"),
                  i18n::Text("Holstered weapons and items hide on everyone in a settlement.") } } } } },
        { "@weapons", i18n::Text("Weapons"), i18n::Text("Which weapons show on the body"), icon::Weapon,
          { { i18n::Text("Guns"),
              { { "bPistols", d.pistols, i18n::Text("Pistols"), i18n::Text("Pistols on the thighs.") },
                { "bRifles", d.rifles, i18n::Text("Rifles"), i18n::Text("Rifles and shotguns on the back.") },
                { "bHeavyGuns", d.heavyGuns, i18n::Text("Heavy guns"),
                  i18n::Text("Miniguns, Fat Men and missile launchers are large and clip into the body.") } } },
            { i18n::Text("Melee"),
              { { "bOneHandMelee", d.oneHandMelee, i18n::Text("One-handed melee"), i18n::Text("Swords, axes and maces.") },
                { "bTwoHandMelee", d.twoHandMelee, i18n::Text("Two-handed melee"), i18n::Text("Two-handed swords, hammers and staves.") },
                { "bKnives", d.knives, i18n::Text("Knives"), i18n::Text("Knives in the knife sheath.") } } },
            { i18n::Text("Bows and shields"),
              { { "bBows", d.bows, i18n::Text("Bows"), i18n::Text("Bows on the back.") },
                { "bQuiver", d.quiver, i18n::Text("Quiver with a bow"), i18n::Text("With a bow equipped, show the arrows' quiver on the back.") },
                { "bShieldOnBack", d.shieldOnBack, i18n::Text("Sheathed shield on the back"),
                  i18n::Text("Carry a sheathed shield on the back instead of the arm.") } } } } },
        { "@favorites", i18n::Text("Favorites"), i18n::Text("Favorited weapons and items on the body"), icon::Star,
          { { {}, { { "bFavorites", d.favorites, i18n::Text("Favorited weapons"), i18n::Text("Your other favorited weapons ride in the free holsters.") },
                    { "bGrenade", d.grenade, i18n::Text("Equipped grenade"), i18n::Text("Your equipped grenade or mine shows on the belt.") },
                    { "bAid", d.aid, i18n::Text("Favorited aid items"),
                      i18n::Text("Your first four favorited meds, food and drinks ride in the belt pouches. Move the pouches in the placement editor.") },
                    { "bOtherFavorites", d.otherFavorites, i18n::Text("Other favorited items"),
                      i18n::Text("Your other favorited items share the four belt pouches with aid items, in quick-key order.") },
                    { "iBeltItemSize", {}, i18n::Text("Belt item size"),
                      i18n::Text("How big the grenade, meds, food and other items on the belt show, in percent of their real size. Weapons in holsters keep their size."),
                      d.beltItemSize } } } } },
        { "@look", i18n::Text("Look"), i18n::Text("Sway and weapon effects"), icon::Eye,
          { { {}, { { "bSway", d.sway, i18n::Text("Sway while moving"), i18n::Text("Holstered weapons swing a little on their straps as you run and jump.") },
                    { "bWeaponFX", d.weaponFX, i18n::Text("Weapon effects"), i18n::Text("Glows, sight dots, glass and particles on holstered weapons.") } } } } },
    };
}

void DrawRow(const Document& d, const Row& row)
{
    ImGui::PushID(row.key);
    if (row.percent) {
        const int before = BeltItemSize(d, row.percent);
        int value = before;
        w::BeginRow(row.label, value != row.percent);
        if (w::SliderInt("##size", value, kSmallest, 100, "%d%%") && value != before) Store().Update([&](Document& doc) { doc.Set(kTable, row.key, value); });
        w::EndRow(row.help);
        ImGui::PopID();
        return;
    }
    const bool on = d.GetBool(kTable, row.key, row.fallback);
    w::BeginRow(row.label, on != row.fallback);
    if (w::Switch("##on", on)) Store().Update([&](Document& doc) { doc.Set(kTable, row.key, !on); });
    w::EndRow(row.help);
    ImGui::PopID();
}

// Vehicles' and Teams' overview tile.
bool Tile(const char* id, const std::string& title, const std::string& summary, const char* glyph, float width)
{
    namespace skin = w::skin;
    const auto accent = skin::Active() ? skin::P().accent : theme::Accent;
    const auto ink = skin::Active() ? skin::P().text : theme::Text;
    const auto dim = skin::Active() ? skin::P().dim : theme::Muted;
    const float font = ImGui::GetFontSize(), height = std::max(theme::Px(62), font * 2.8F);
    const auto a = ImGui::GetCursorScreenPos();
    const ImVec2 b{ a.x + width, a.y + height };
    const bool pressed = ImGui::InvisibleButton(id, { width, height }, ImGuiButtonFlags_EnableNav);
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(a, b, theme::Backdrop(skin::Active() ? skin::P().field : theme::Surface));
    draw->AddRect(a, b, hot ? accent : skin::Active() ? skin::P().faint : theme::Border);
    const float mid = (a.y + b.y) * 0.5F, x = a.x + theme::Px(52);
    auto* icons = theme::CurrentFonts().body;
    draw->AddText(icons, font, { a.x + theme::Px(16), mid - font / 2 }, accent, glyph);
    draw->PushClipRect(a, { b.x - theme::Px(30), b.y }, true);
    draw->AddText({ x, mid - font - theme::Px(2) }, hot ? accent : ink, title.c_str());
    draw->AddText({ x, mid + theme::Px(2) }, dim, summary.c_str());
    draw->PopClipRect();
    draw->AddText(icons, font, { b.x - theme::Px(24), mid - font / 2 }, accent, icon::Right);
    return pressed;
}

class Page final : public fusionui::Client
{
public:
    void OnDeviceLost() override { editor.OnDeviceLost(); }

    void Index()
    {
        std::vector<fusionui::SettingsEntry> entries;
        for (const auto& category : Categories())
            for (const auto& group : category.groups)
                for (const auto& row : group.rows) entries.push_back({ row.label, category.title, row.help, category.id });
        entries.push_back({ i18n::Text("Edit placements"), i18n::Text("Placement editor"), EditorSummary(), kEditorId });
        fusionui::SetSettingsIndex(*this, entries);
    }

    void DrawSettingsNavigation(const fusionui::FrameContext&) override
    {
        if (w::NavigationItem("##overview", i18n::Text("Overview").c_str(), "\xEF\x80\x95", !searching && selected == 0)) Select(0);
        std::size_t i = 0;
        for (const auto& category : Categories()) {
            ++i;
            if (w::NavigationItem(category.id, category.title.c_str(), category.glyph, !searching && selected == i)) Select(i);
        }
        if (w::NavigationItem(kEditorId, i18n::Text("Placement editor").c_str(), icon::Pointer, !searching && selected == i + 1)) Select(i + 1);
    }

    void Draw(const fusionui::FrameContext& frame) override
    {
        theme::SyncColors();
        const auto categories = Categories();
        const auto editorIndex = categories.size() + 1;
        if (const auto query = fusionui::SettingsSearch(); query != header) {
            header = query;
            searching = !query.empty();
            resetScroll = true;
        }
        if (const auto jump = fusionui::TakeSettingsJump(*this)) {
            for (std::size_t i = 0; i < categories.size(); ++i)
                if (jump->page == categories[i].id) Select(i + 1);
            if (jump->page == kEditorId) Select(editorIndex);
        }
        if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            const auto count = editorIndex + 1;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) Select((selected + 1) % count);
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) Select((selected + count - 1) % count);
        }
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("holsterSettings", { -theme::Px(24), -theme::Px(16) });
        if (std::exchange(resetScroll, false)) ImGui::SetScrollY(0);
        const auto d = Store().Load();
        if (searching) {
            w::Title(i18n::Text("Holsters and Favorites"));
            bool found = false;
            for (const auto& category : categories) {
                bool heading = false;
                for (const auto& group : category.groups)
                    for (const auto& row : group.rows) {
                        if (!fusionui::SettingsMatches(row.label, row.help)) continue;
                        if (!heading) w::Heading(category.title);
                        heading = found = true;
                        DrawRow(d, row);
                    }
            }
            if (!found) w::Muted(i18n::Text("No matching holster settings."));
        } else if (selected == 0) {
            Overview(categories);
        } else if (selected == editorIndex) {
            w::Title(i18n::Text("Placement editor"));
            w::Muted(EditorSummary());
            if (w::Switch(i18n::Text("Edit placements").c_str(), editing)) editing = !editing;
            if (editing) editor.Draw(frame);
        } else {
            const auto& category = categories[selected - 1];
            w::Title(category.title);
            for (const auto& group : category.groups) {
                if (!group.title.empty()) w::Heading(group.title);
                for (const auto& row : group.rows) DrawRow(d, row);
            }
        }
        ImGui::EndChild();
    }

private:
    static std::string EditorSummary() { return i18n::Text("Drag each weapon where you want it on the body"); }

    void Select(std::size_t index)
    {
        selected = index;
        searching = false;
        resetScroll = true;
    }

    void Overview(const std::vector<Category>& categories)
    {
        w::Title(i18n::Text("Holsters and Favorites"));
        w::Muted(i18n::Text("The weapons you aren't holding and your favorites, shown on the body."));
        ImGui::Dummy({ 0, theme::Px(4) });
        const float width = ImGui::GetContentRegionAvail().x, gap = theme::Px(12);
        const int columns = width > theme::Px(760) ? 2 : 1;
        const float tile = columns == 2 ? (width - gap) / 2 : width;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { gap, theme::Px(8) });
        std::size_t i = 0;
        for (const auto& category : categories) {
            if (columns == 2 && i % 2) ImGui::SameLine();
            ++i;
            if (Tile(category.id, category.title, category.summary, category.glyph, tile)) Select(i);
        }
        if (columns == 2 && i % 2) ImGui::SameLine();
        if (Tile(kEditorId, i18n::Text("Placement editor"), EditorSummary(), icon::Pointer, tile)) Select(i + 1);
        ImGui::PopStyleVar();
    }

    std::size_t selected = 0;
    bool searching = false, resetScroll = false, editing = false;
    std::string header;
    EditorPanel editor;
};
Page page;
}  // namespace

Values Load()
{
    const auto document = Store().Load();
    const Values defaults;
    return { .enabled = document.GetBool(kTable, "bEnabled", defaults.enabled),
             .npcs = document.GetBool(kTable, "bNPCs", defaults.npcs),
             .npcCarried = document.GetBool(kTable, "bNPCCarried", defaults.npcCarried),
             .heavyGuns = document.GetBool(kTable, "bHeavyGuns", defaults.heavyGuns),
             .pistols = document.GetBool(kTable, "bPistols", defaults.pistols),
             .rifles = document.GetBool(kTable, "bRifles", defaults.rifles),
             .oneHandMelee = document.GetBool(kTable, "bOneHandMelee", defaults.oneHandMelee),
             .twoHandMelee = document.GetBool(kTable, "bTwoHandMelee", defaults.twoHandMelee),
             .knives = document.GetBool(kTable, "bKnives", defaults.knives),
             .bows = document.GetBool(kTable, "bBows", defaults.bows),
             .quiver = document.GetBool(kTable, "bQuiver", defaults.quiver),
             .shieldOnBack = document.GetBool(kTable, "bShieldOnBack", defaults.shieldOnBack),
             .favorites = document.GetBool(kTable, "bFavorites", defaults.favorites),
             .grenade = document.GetBool(kTable, "bGrenade", defaults.grenade),
             .aid = document.GetBool(kTable, "bAid", defaults.aid),
             .otherFavorites = document.GetBool(kTable, "bOtherFavorites", defaults.otherFavorites),
             .beltItemSize = BeltItemSize(document, defaults.beltItemSize),
             .sway = document.GetBool(kTable, "bSway", defaults.sway),
             .weaponFX = document.GetBool(kTable, "bWeaponFX", defaults.weaponFX),
             .corpses = document.GetBool(kTable, "bCorpses", defaults.corpses),
             .hideUnarmored = document.GetBool(kTable, "bHideUnarmored", defaults.hideUnarmored),
             .hideInSettlements = document.GetBool(kTable, "bHideInSettlements", defaults.hideInSettlements) };
}

void RegisterPage()
{
    (void)Load();  // writes the shipped TOML on first run
    fusionui::Register(page, { .name = "B21_HolstersSettings", .settings = true, .settingsLabel = "Holsters and Favorites",
                               .settingsIcon = "\xEE\x95\x8E" /* e54e person-rifle */, .settingsCategory = "Fusion",
                               .settingsReset = [] { Store().Reset(); } });
    page.Index();
}

}  // namespace b21hs::settings
