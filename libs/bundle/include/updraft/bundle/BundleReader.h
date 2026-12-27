// +--------------------------------------------------------------------------------------------------+
// | File:        BundleReader.h                                                                      |
// | Description: Opens what a machine sealed.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/bundle/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::bundle
{

// Opens what a machine sealed. The machine's own words, whose signature says so; still untrusted: only plain
// files, one folder deep, listed in front, for the command and machine that were asked. All of it or a reason.
class UPDRAFT_BUNDLE_EXPORT BundleReader
{
public:
    static constexpr std::int64_t kMaxTar = 48 * 1024 * 1024;

    struct UPDRAFT_BUNDLE_EXPORT Bundle
    {
        std::string tar;                // the checked archive
        std::vector<std::string> files; // <entry>/<file>
        std::string problem;            // a sentence when it is not one
        bool unchecked = false;

        bool ok() const { return problem.empty(); }
    };

    // `base64`: the command's "file" output, joined. `mySecret`: the key that signed the command. `machineKeys`: the
    // machine's, as far as somebody vouched for them; empty = `unchecked` says that nobody can tell who made it.
    static Bundle open(std::string_view base64, std::string_view mySecret, std::string_view command,
                       std::string_view machine, const std::vector<std::string>& machineKeys);
    static std::string content(const Bundle& b, const std::string& path); // one of its files; "" when it is not there
    static Bundle read(std::string_view compressed, std::string_view command, std::string_view machine);

private:
    static BundleReader::Bundle no(std::string why);

    static std::string unpack(std::string_view compressed, std::string* tar);
    static bool plainPath(const std::string& path);
    static std::string checkList(const std::string& json, std::string_view command, std::string_view machine,
                                 const std::vector<std::string>& files);
};

} // namespace updraft::bundle
