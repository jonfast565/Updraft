// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyEditor.h                                                                      |
// | Description: Edits channels.json (the push/recall control plane).                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::publish
{

// Edits channels.json (the push/recall control plane). Unknown keys are preserved. Every mutation validates its
// inputs and returns an empty string or the reason it refused; `finish()` bumps the serial, re-validates the whole
// document with the agent's own parser and signs it.
class UPDRAFT_PUBLISH_EXPORT PolicyEditor
{
public:
    static base::Result<PolicyEditor> parse(std::string_view json); // empty input = a new empty policy
    static PolicyEditor empty();

    // Make `version` the target of `channel` (the old target becomes `previous`, which is what recalled/out-of-rollout
    // machines use).
    std::string promote(const std::string& product, const std::string& channel, const std::string& version,
                        int rolloutPct = 100);

    // Scheduling and pre-download for a channel's target (fields left unset are not changed).
    struct ChannelOptions
    {
        std::optional<std::string>
            installAt; // "" removes it; not before this moment (no UTC offset = each machine's local time)
        std::optional<bool> predownload;    // machines outside the rollout download the target too and hold it
        std::optional<std::string> next;    // a version to download and hold without targeting it yet; "" removes it
        std::optional<int> forceAfterHours; // -1 removes it
    };

    std::string setChannelOptions(const std::string& product, const std::string& channel,
                                  const ChannelOptions& options);
    // When a host group's machines may install: {"install_at": ...} and/or {"days": [...], "at": "03:00",
    // "duration_minutes": 120}
    std::string setSchedule(const std::string& product, const std::string& group, const base::Json& schedule);
    std::string clearSchedule(const std::string& product, const std::string& group);
    std::string setRollout(const std::string& product, const std::string& channel, int rolloutPct);
    // Recall: add to `recalled`; channels targeting it fall back to their `previous` (or `fallbackTo`). Machines on it
    // get moved.
    std::string recall(const std::string& product, const std::string& version, const std::string& fallbackTo = {});
    std::string unrecall(const std::string& product, const std::string& version);
    std::string pin(const std::string& product, const std::string& key,
                    const std::string& version); // key: machine:<id> | host-group:<name>
    std::string unpin(const std::string& product, const std::string& key);
    std::string setPlatformOverride(const std::string& product, const std::string& platform, const std::string& channel,
                                    const std::string& version);
    std::string clearPlatformOverride(const std::string& product, const std::string& platform,
                                      const std::string& channel);

    // A person's word that machines may go back (model/StepBack.h). It takes the place of one for the same two
    // versions; ended ones go at finish().
    std::string addStepBack(const std::string& document, const std::string& signatures);

    static constexpr int kMaxValidDays = 3650;
    static constexpr int kDefaultValidDays = 90; // of a new policy: whoever holds updates back can't do so for longer
    // The policy expires `days` after each signing, so every later edit renews it; 0 = it never expires.
    std::string setValidity(int days);

    bool expires() const { return m_root.contains("expires"); }

    // A month before its date, or in the last third of a shorter validity: of any signed document with "expires" and
    // "valid_days".
    static bool renewalDue(std::string_view json, base::TimePoint now);

    // Human-readable notes from the last mutation (e.g. "pin machine:x still targets the recalled version").
    const std::vector<std::string>& warnings() const { return m_warnings; }

    void clearWarnings() { m_warnings.clear(); }

    std::string json() const
    {
        return m_root.dump();
    } // as it is now: not signed, and with the serial of the one before

    std::int64_t serial() const { return m_root["serial"].asInt(); }

    struct Signed
    {
        std::string json;
        std::string signature;
        std::int64_t serial = 0;
        std::string expires;
    };

    // The new signed document, or nullopt with the reason in `error`.
    std::optional<Signed> finish(std::string_view secretKey, std::string* error,
                                 base::TimePoint now = base::Time::now());

private:
    base::Json::Object product(const std::string& name) const { return m_root["products"][name].object(); }

    void setProduct(const std::string& name, base::Json::Object p);
    void dropEnded(base::TimePoint now);
    static bool usesNewKeys(const base::Json& root);
    static bool hasNewKeys(const base::Json& channel);
    // Both change one channel's entry, "" taking the key out; what they return is why not.
    std::string setInstallAt(base::Json::Object* entry, const std::string& installAt);
    static std::string setNext(base::Json::Object* entry, const base::Json::Object& product, const std::string& next);

    base::Json m_root;
    std::vector<std::string> m_warnings;
};

} // namespace updraft::publish
