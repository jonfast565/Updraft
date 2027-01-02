// +--------------------------------------------------------------------------------------------------+
// | File:        KeeperMark.h                                                                        |
// | Description: The small file beside the client's records that tells the keeper how the client     |
// |              ended, and the next client why the one before did.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Keeper.h"

#include <string>

namespace updraft::legacy
{

class Host;

// The small file beside the client's records that tells the keeper how the client ended, and the next client why the
// one before did. Nothing depends on it but that: without it the client counts as quit by a person.
class UPDRAFT_LEGACY_EXPORT KeeperMark
{
public:
    KeeperMark(Host& host, const std::string& folder);

    void runs() const;                       // the client has started; why the one before fell stays known
    void replacing() const;                  // it ends, because a newer version takes its place
    void quit() const;                       // a person ended it
    void fell(const std::string& why) const; // it can't go on

    Keeper::Mark read() const;
    std::string whyItFell() const; // "" = it didn't, or nobody knows

private:
    static constexpr std::size_t kMost = 512;
    void write(const std::string& text) const;
    std::string text() const;

    Host& m_host;
    std::string m_file;
};

} // namespace updraft::legacy
