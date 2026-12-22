#pragma once
#include "updraft/bundle/Export.h"
#include "updraft/fleet/Collect.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace updraft::bundle {

// Packs the files of the named entries: <entry>/<file> in a tar with a list (bundle.json) in front, compressed and sealed to
// the key the command carries. Folder names of the machine are left out: they can hold a person's name.
class UPDRAFT_BUNDLE_EXPORT BundleMaker {
public:
    static constexpr int kMaxFiles = 200;                               // per entry, the newest
    static constexpr std::int64_t kMaxRaw = 32 * 1024 * 1024;           // before it is compressed: it is all in memory
    static constexpr const char *kList = "bundle.json";
    struct UPDRAFT_BUNDLE_EXPORT Options {
        std::map<std::string, std::vector<std::string>> entries;        // the owner's: name -> patterns
        std::string command, machine;                                   // written into the list, so that a swapped bundle shows
        std::string never;                                              // a folder nothing is taken from (the agent's own state)
        std::size_t maxSealed = 0;
        const std::atomic<bool> *cancel = nullptr;
        std::map<std::string, std::map<std::string, std::string>> whole = {};   // name -> file -> its bytes: made for this, never cut
    };
    struct UPDRAFT_BUNDLE_EXPORT Result {
        std::string code;                 // "" | nothing | too-large | cancelled | seal
        std::string sealed;
        std::string summary;              // a line per entry, for the command's output: counts and sizes, no file names
        bool ok() const { return code.empty(); }
    };
    // Logs too long for the limit are cut to their newest part, shorter each time, before it gives up.
    static Result make(const fleet::Collect &what, const Options &o);

private:
    struct File { std::string name, data; std::int64_t size = 0; };
    struct Entry { std::string name; std::vector<File> files; int skipped = 0; };
    static Entry made(const std::string &name, const std::map<std::string, std::string> &files, std::int64_t *room);
    static Entry gather(const std::string &name, const Options &o, std::int64_t tail, std::int64_t *room);
    static std::string archive(const std::vector<Entry> &entries, const Options &o);
    static std::string list(const std::vector<Entry> &entries, const Options &o);
    static std::string safeName(const std::string &path);
    static std::string summary(const std::vector<Entry> &entries);
    static bool cancelled(const Options &o) { return o.cancel && *o.cancel; }
};

} // namespace updraft::bundle
