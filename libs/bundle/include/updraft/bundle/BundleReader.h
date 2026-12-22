#pragma once
#include "updraft/bundle/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::bundle {

// Opens what a machine sealed. The relay cannot read a bundle, but anybody can make one, so its content is untrusted: only plain
// files, one folder deep, listed in front, for the command and machine that were asked. All of it or a reason.
class UPDRAFT_BUNDLE_EXPORT BundleReader {
public:
    static constexpr std::int64_t kMaxTar = 48 * 1024 * 1024;
    struct UPDRAFT_BUNDLE_EXPORT Bundle {
        std::string tar;                       // the checked archive
        std::vector<std::string> files;        // <entry>/<file>
        std::string problem;                   // a sentence when it is not one
        bool ok() const { return problem.empty(); }
    };
    // `base64`: the command's "file" output, joined. `signingKey`: the publisher's secret key that signed the command.
    static Bundle open(std::string_view base64, std::string_view signingKey, std::string_view command, std::string_view machine);
    static std::string content(const Bundle &b, const std::string &path);   // one of its files; "" when it is not there
    static Bundle read(std::string_view compressed, std::string_view command, std::string_view machine);

private:
    static std::string unpack(std::string_view compressed, std::string *tar);
    static bool plainPath(const std::string &path);
    static std::string checkList(const std::string &json, std::string_view command, std::string_view machine, const std::vector<std::string> &files);
};

} // namespace updraft::bundle
