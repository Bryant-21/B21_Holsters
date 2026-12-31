#include "pch.h"

#include "Holsters.h"
#include "Settings.h"
#include "UiText.h"

#include "fusionframework/Log.h"
#include "fusionframework/Require.h"
#include "fusionframework/Translations.h"

static_assert(COMMONLIB_RUNTIMECOUNT == 3);
extern "C" F4SE::PluginVersionData F4SEPlugin_Version;

namespace {

void on_message(F4SE::MessagingInterface::Message* a_msg)
{
    if (a_msg && a_msg->type == F4SE::MessagingInterface::kGameDataReady) {
        fusionframework::translations::Load("B21_Holsters");
        b21hs::holsters::Install();
    }
}

}  // namespace

// Old-gen (1.10.163) loader path. PluginVersionData (F4SEPlugin_Version) is read only by
// NG/AE F4SE; the pre-NG F4SE on 1.10.163 never sees the plugin without this classic Query
// export. NG/AE F4SE prefer the version data and ignore Query.
F4SE_EXPORT bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
    if (!a_f4se || !a_info || a_f4se->IsEditor()) return false;
    if (a_f4se->RuntimeVersion() != F4SE::RUNTIME_1_10_163) return false;
    a_info->infoVersion = F4SE::PluginInfo::kVersion;
    a_info->name = "B21_Holsters";
    a_info->version = F4SEPlugin_Version.pluginVersion;
    return true;
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
    F4SE::InitInfo info{};
    info.log = false;
    F4SE::Init(a_f4se, info);
    fusionframework::log::Init("B21_Holsters");
    spdlog::info("B21_Holsters loaded (runtime {:08X})", a_f4se->RuntimeVersion().pack());
    if (!fusionframework::require::Check("Holsters", {fusionframework::require::kFramework}).empty())
        return true;
    b21hs::i18n::textSource = [](std::string_view english) { return fusionframework::translations::Text(english); };

    b21hs::settings::RegisterPage();
    if (auto* msg = F4SE::GetMessagingInterface(); !msg || !msg->RegisterListener(on_message)) {
        spdlog::error("RegisterListener failed; holsters disabled");
    }
    return true;
}
