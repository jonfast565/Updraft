#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/Trust.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace updraft {

// The highest serial a machine accepted of one kind of document, for each account that signed one. Only accounts that may still sign it
// count: a stolen server could otherwise use up the serials, and what everybody else signs would be refused for ever after.
class UPDRAFT_MODEL_EXPORT AcceptedSerials {
public:
    AcceptedSerials(std::string right) : m_right(std::move(right)) {}
    // false (and nothing taken over) when the record is damaged: starting empty would accept an old document again.
    bool restore(std::string_view saved);
    std::string toJson() const;                  // "" while nothing was accepted

    enum class Verdict { Newer, Same, Older, Conflict };   // Conflict: another document with the serial of the last one
    Verdict judge(std::int64_t serial, std::string_view sha256, const Trust &trust, std::string_view machineId) const;
    void accept(const std::string &account, std::int64_t serial, const std::string &sha256);
    // Whether the one accepted last still counts: its signer may still sign such a document.
    bool lastCounts(const Trust &trust, std::string_view machineId) const;
    const std::string &lastAccount() const { return m_last; }
    std::int64_t lastSerial() const { return m_by.empty() ? -1 : m_by.at(m_last).serial; }   // -1: nothing yet

private:
    struct Entry { std::int64_t serial; std::string sha256; };
    bool counts(const std::string &account, const Trust &trust, std::string_view machineId) const;
    std::string m_right, m_last;
    std::map<std::string, Entry> m_by;
};

} // namespace updraft
