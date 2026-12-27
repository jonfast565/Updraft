// +--------------------------------------------------------------------------------------------------+
// | File:        AcceptedSerials.h                                                                   |
// | Description: The highest serial a machine accepted of one kind of document, for each account     |
// |              that signed one.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/Trust.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// The highest serial a machine accepted of one kind of document, for each account that signed one. Only accounts that
// may still sign it count: a stolen server could otherwise use up the serials, and what everybody else signs would be
// refused for ever after.
class UPDRAFT_MODEL_EXPORT AcceptedSerials
{
public:
    AcceptedSerials(std::string right)
        : m_right(std::move(right))
    {}

    // false (and nothing taken over) when the record is damaged: starting empty would accept an old document again.
    bool restore(std::string_view saved);
    std::string toJson() const; // "" while nothing was accepted

    enum class Verdict
    {
        Newer,
        Same,
        Older,
        Conflict
    }; // Conflict: another document with the serial of the last one
    Verdict judge(std::int64_t serial, std::string_view sha256, const Trust& trust, std::string_view machineId) const;
    void accept(const std::string& account, std::int64_t serial, const std::string& sha256);

    // A document that was checked and read: what to call it, and whose signature counted.
    struct Offered
    {
        std::string name;
        std::int64_t serial = 0;
        std::string sha256;
        std::string signer;
    };

    using Save = std::function<bool(std::string* why)>;
    // Lets it in, for policies and catalogues of every client: "" once `save` kept that it was accepted, so that
    // nothing older is ever again. Else why it is ignored, and this is as before. The same one with another signature
    // is remembered by its new signer, too.
    std::string admit(const Offered& d, const Trust& trust, std::string_view machineId, const Save& save);
    // Whether the one accepted last still counts: its signer may still sign such a document.
    bool lastCounts(const Trust& trust, std::string_view machineId) const;

    const std::string& lastAccount() const { return m_last; }

    // Whose word the last one is: its signer, unless somebody signed a newer one, whose signature may count for nothing
    // now. Whoever hands out the files could otherwise bring out what a person signed long ago. "" = nobody's.
    std::string newestBy() const;

    bool isLast(std::string_view sha256) const { return !m_by.empty() && m_by.at(m_last).sha256 == sha256; }

    std::int64_t lastSerial() const { return m_by.empty() ? -1 : m_by.at(m_last).serial; } // -1: nothing yet

private:
    struct Entry
    {
        std::int64_t serial;
        std::string sha256;
    };

    bool counts(const std::string& account, const Trust& trust, std::string_view machineId) const;
    std::string m_right;
    std::string m_last;
    std::map<std::string, Entry> m_by;
};

} // namespace updraft
