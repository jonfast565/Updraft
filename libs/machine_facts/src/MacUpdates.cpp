#include "updraft/machine_facts/MacUpdates.h"

#include "updraft/machine_facts/MacPreferences.h"

#include <algorithm>
#include <array>

namespace updraft::agent
{

using base::Json;
using Is = SystemState::Is;

namespace
{

constexpr const char* kSoftwareUpdate = "com.apple.SoftwareUpdate";
constexpr const char* kLooks = "AutomaticCheckEnabled";
constexpr std::array<const char*, 5> kUpdateKeys
{
    kLooks, "AutomaticDownload", "AutomaticallyInstallMacOSUpdates", "ConfigDataInstall", "CriticalUpdateInstall"
};

}

// Without the value macOS looks for updates by itself. macOS 27 always does, and takes the value out again.
bool MacUpdates::on(const char* key, const Json& value)
{
    return value["value"].asString() == "1" || (key == kLooks && value.isNull());
}

bool MacUpdates::same(const Json& a, const Json& b) const
{
    const auto matches = [&](const char* key)
    {
        return a[key] == b[key] || (key == kLooks && on(key, a[key]) && on(key, b[key]));
    };

    return std::ranges::all_of(kUpdateKeys, matches);
}

SystemPart::Seen MacUpdates::look(const SystemItem&)
{
    const MacPreferences all(m_host);
    Json now = Json::Object{};
    bool allOn = true;
    bool managed = false;

    for (const char* key : kUpdateKeys)
    {
        const auto [read, value] = all.get(kSoftwareUpdate, key);

        if (!read)
        {
            return { { Is::Unknown, "failed" }, {} };
        }

        now.set(key, value);
        allOn = allOn && on(key, value);
        managed = managed || all.managed(kSoftwareUpdate, key);
    }

    return
    {
        managed ? SystemState{ Is::Elsewhere, "managed" } : SystemState{ allOn ? Is::InPlace : Is::Differs, "" },
        now
    };
}

SystemPart::Done MacUpdates::apply(const SystemItem& i, const Json& now)
{
    Json missing = Json::Object{};

    for (const char* key : kUpdateKeys)
    {
        if (!on(key, now[key]))
        {
            missing.set(key, Json().set("type", "boolean").set("value", "1"));
        }
    }

    return restore(i, missing);
}

SystemPart::Done MacUpdates::restore(const SystemItem&, const Json& before)
{
    for (const auto& [key, value] : before.object())
    {
        if (const std::string why = MacPreferences(m_host).set(kSoftwareUpdate, key, value); !why.empty())
        {
            return { false, why };
        }
    }

    return {};
}

} // namespace updraft::agent
