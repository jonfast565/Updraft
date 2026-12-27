// +--------------------------------------------------------------------------------------------------+
// | File:        BundleMaker.h                                                                       |
// | Description: Packs the files of the named entries: <entry>/<file> in a tar with a list           |
// |              (bundle.json) in front, compressed and signed by the machine and sealed to those    |
// |              who signed the command.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/bundle/BundlePack.h"
#include "updraft/bundle/Export.h"
#include "updraft/fleet/Collect.h"
#include "updraft/model/SealedOutput.h"

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace updraft::bundle
{

// Packs the files of the named entries: <entry>/<file> in a tar with a list (bundle.json) in front, compressed and
// signed by the machine and sealed to those who signed the command. Folder names of the machine are left out: they can
// hold a person's name.
class UPDRAFT_BUNDLE_EXPORT BundleMaker
{
public:
    static constexpr std::int64_t kMaxRaw = 32 * 1024 * 1024; // before it is compressed: it is all in memory

    struct UPDRAFT_BUNDLE_EXPORT Options
    {
        std::map<std::string, std::vector<std::string>> entries; // the owner's: name -> patterns
        // written into the list, so that a swapped bundle shows
        std::string command;
        std::string machine;
        std::string never;                // a folder nothing is taken from (the agent's own state)
        std::vector<std::string> readers; // the keys of those who signed the command
        SealedOutput::Sign sign;          // with the machine's key
        std::size_t maxSealed = 0;
        const std::atomic<bool>* cancel = nullptr;
        std::map<std::string, std::map<std::string, std::string>>
            whole = {}; // name -> file -> its bytes: made for this, never cut
    };

    struct UPDRAFT_BUNDLE_EXPORT Result
    {
        std::string code; // "" | nothing | too-large | cancelled | seal
        std::string sealed;
        std::string summary; // a line per entry, for the command's output: counts and sizes, no file names

        bool ok() const { return code.empty(); }
    };

    // Logs too long for the limit are cut to their newest part, shorter each time, before it gives up.
    static Result make(const fleet::Collect& what, const Options& o);

private:
    using Entry = BundlePack::Entry;

    static std::string fileName(const std::string& path);

    static Entry made(const std::string& name, const std::map<std::string, std::string>& files, std::int64_t* room);
    static Entry gather(const std::string& name, const Options& o, std::int64_t tail, std::int64_t* room);
    static std::vector<std::string> pathsOf(const std::string& name, const Options& o); // each file once
    static void addNew(const std::vector<std::string>& found, std::vector<std::string>* paths);
    static std::string archive(const std::vector<Entry>& entries, const Options& o);

    static bool cancelled(const Options& o) { return o.cancel && *o.cancel; }
};

} // namespace updraft::bundle
