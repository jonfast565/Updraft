// +--------------------------------------------------------------------------------------------------+
// | File:        BundlePack.h                                                                        |
// | Description: The archive of a collect command: <entry>/<file> in a tar with a list (bundle.json) |
// |              in front.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/bundle/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::bundle
{

// The archive of a collect command: <entry>/<file> in a tar with a list (bundle.json) in front. Only the format:
// whoever uses it finds and reads the files (BundleMaker on the agent, legacy::Collector on old systems) and compresses
// what is written.
class UPDRAFT_BUNDLE_EXPORT BundlePack
{
public:
    static constexpr const char* kList = "bundle.json";
    static constexpr int kMaxFiles = 200; // per entry, the newest

    struct File
    {
        std::string name;
        std::string data;
        std::int64_t size = 0;
    }; // `size`: of the whole file, when `data` is only its end

    struct Entry
    {
        std::string name;
        std::vector<File> files;
        int skipped = 0;
    };

    using Sink = std::function<bool(std::string_view)>;

    // The command and the machine are written into the list, so that a swapped bundle shows.
    static bool write(const std::vector<Entry>& entries, const std::string& command, const std::string& machine,
                      base::TimePoint now, const Sink& to);
    static std::string
    safeName(std::string_view fileName); // UTF-8: one every system can unpack, short enough for the archive
    static std::string summary(const std::vector<Entry>& entries); // a line per entry: counts and sizes, no file names
    static bool matches(std::string_view pattern, std::string_view name); // * and ? of a file name

private:
    static std::string list(const std::vector<Entry>& entries, const std::string& command, const std::string& machine,
                            base::TimePoint now);
};

} // namespace updraft::bundle
