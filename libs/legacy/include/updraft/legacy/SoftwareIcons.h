// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareIcons.h                                                                     |
// | Description: The plain pictures of the catalogue's packages (SoftwareIcon), fetched from the     |
// |              update folder and kept beside the state.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/model/SoftwareIcon.h"
#include "updraft/model/SoftwareOffer.h"

#include <set>
#include <string>
#include <vector>

namespace updraft::legacy
{

// The plain pictures of the catalogue's packages (SoftwareIcon), fetched from the update folder and kept beside the
// state. The client fetches them, its window draws them.
class UPDRAFT_LEGACY_EXPORT SoftwareIcons
{
public:
    SoftwareIcons(Host& host, const Config& config, const std::string& folder);
    // `wanted`: what is offered here, by SHA-256; what else is kept goes. One that can't be had is no trouble: it is
    // tried again later.
    void fetch(const std::vector<std::string>& wanted);

    static constexpr const char* kFolder = "icons";
    static constexpr int kMostAtOnce = 100;           // the rest at the next check
    static std::string file(const std::string& hash); // short enough for every system: "1a2b3c4d.raw"
    // What to draw for a package, always SoftwareIcon::kPlainBytes long: `bytes` when they are the picture the
    // catalogue names, else a plain one for its category, which is one of the ids that a new catalogue starts with.
    static std::string picture(const std::string& bytes, const std::string& hash, const std::string& category);
    // The same picture with a mark in the corner of its large side: the small one stands beside words.
    static std::string marked(std::string picture, SoftwareOffer::Mark mark);
    // The picture as a screen can show it: `side` rows of red, green and blue, laid on `paper`, with dots of other
    // colours where it has few.
    enum class Colours
    {
        All,
        Sixteen,
        BlackAndWhite
    }; // the sixteen that every Windows has
    static std::string on(const std::string& picture, int side, SoftwareIcon::Pixel paper, Colours colours);

private:
    static void nearest(int (&rgb)[3], Colours colours);
    static void dot(SoftwareIcon::Pixel pixel, SoftwareIcon::Pixel paper, Colours colours, int* here, int* under,
                    std::string* out);
    static std::string drawn(const std::string& category);
    bool fetchOne(const std::string& hash);

    std::string path(const std::string& hash) const { return m_host.paths().join(m_folder, file(hash)); }

    Host& m_host;
    const Config& m_config;
    std::string m_folder;
};

} // namespace updraft::legacy
