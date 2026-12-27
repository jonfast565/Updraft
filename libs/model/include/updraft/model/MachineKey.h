// +--------------------------------------------------------------------------------------------------+
// | File:        MachineKey.h                                                                        |
// | Description: "I am this machine, and this is my key", signed with that key, and with the one     |
// |              before it when the key is renewed.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"
#include "updraft/model/Signatures.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// "I am this machine, and this is my key", signed with that key, and with the one before it when the key is renewed. So
// the statements of a machine are a chain: whoever knows an earlier key can follow it to the present one, whatever a
// server in between says.
//
//   {"format": 1, "statement": "<base64 of {"machine": "<id>", "key": "<base64>"}>", "signatures": [...]}      (kind
//   `machine`)
class UPDRAFT_MODEL_EXPORT MachineKey
{
public:
    static constexpr std::size_t kMaxBytes = 2048;
    static constexpr std::size_t kMaxChain = 64;

    static constexpr std::chrono::hours kRenewAfter{ 60 * 24 }; // a machine asks for its next key then...
    static constexpr std::chrono::hours kOpensFor{ 31 * 24 }; // ...and the one before opens what was on its way so long

    static bool beforeOpens(base::TimePoint made, base::TimePoint now) { return now <= made + kOpensFor; }

    // What a fleet calls a machine: from its root's key, so two fleets cannot tell that it is the same one.
    static std::string idFor(std::string_view rootKey, std::string_view machineId);
    static bool validId(std::string_view machine); // 8 to 64 lower-case hex digits
    // `before`: the secret key it has now, "" for a machine's first one. "" when a key is not whole.
    static std::string make(const std::string& machine, std::string_view newSecret, std::string_view before = {});
    // Only one that the key it names has signed.
    static std::optional<MachineKey> parse(std::string_view text, std::string* why);

    const std::string& machine() const { return m_machine; }

    const std::string& key() const { return m_key; } // 32 raw bytes

    bool follows(std::string_view keyBefore) const; // that key signed it too

    // From `known` along the chain, oldest first; statements made before `known` are passed over. The last key that
    // follows from it, or `known`.
    static std::string latest(std::string known, const std::string& machine, const std::vector<MachineKey>& chain)
    {
        return since(std::move(known), machine, chain).back();
    }

    static std::vector<std::string> since(std::string known, const std::string& machine,
                                          const std::vector<MachineKey>& chain); // `known` and each one after it

private:
    static std::string_view publicHalf(std::string_view secretKey);

    std::string m_statement;
    std::string m_machine;
    std::string m_key;
    Signatures m_signatures;
};

} // namespace updraft
