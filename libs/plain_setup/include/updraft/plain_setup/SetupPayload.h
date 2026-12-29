// +--------------------------------------------------------------------------------------------------+
// | File:        SetupPayload.h                                                                      |
// | Description: What lies behind the setup program in its file: the list, then the contents of all  |
// |              files in its order as one gzip stream, then where they are and their SHA-256.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/plain_setup/Export.h"
#include "updraft/plain_setup/SetupList.h"
#include "updraft/plain_setup/SetupSource.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::plain_setup
{

// What lies behind the setup program in its file: the list, then the contents of all files in its order as one gzip
// stream, then where they are and their SHA-256. A signature of the finished file may follow, as Windows keeps it.
class UPDRAFT_PLAIN_SETUP_EXPORT SetupPayload
{
public:
    static constexpr std::size_t kTail = 56; // two lengths of 8, a SHA-256, the mark
    static constexpr std::string_view kMark = "UPDPLN01";

    using Sink = std::function<std::string(std::string_view)>;                // "" = go on
    using Progress = std::function<bool(std::int64_t done, std::int64_t of)>; // false = stop

    static std::string tail(std::int64_t list, std::int64_t contents, std::string_view hash);

    // nullopt with "" in *why: this is a program without one.
    static std::optional<SetupPayload> find(SetupSource& source, std::string* why);

    std::string check(SetupSource& source, const Progress& progress) const; // against its SHA-256: "" or why not
    std::string unpack(SetupSource& source, const Sink& sink) const;        // all contents, one after the other

    std::int64_t programSize() const { return m_start; } // what comes before it

    const SetupList& list() const { return m_list; }

private:
    static std::int64_t endOf(SetupSource& source); // where a signature begins, or the file ends
    static std::int64_t number(std::string_view bytes);

    std::int64_t size() const { return m_listSize + m_contents; }

    std::int64_t m_start = 0;
    std::int64_t m_listSize = 0;
    std::int64_t m_contents = 0;
    std::string m_hash;
    SetupList m_list;
};

} // namespace updraft::plain_setup
