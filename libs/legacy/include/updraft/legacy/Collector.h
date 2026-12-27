// +--------------------------------------------------------------------------------------------------+
// | File:        Collector.h                                                                         |
// | Description: The files of a signed collect command: which ones the names mean is in the settings |
// |              (collect.entries).                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/bundle/BundlePack.h"
#include "updraft/fleet/Collect.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// The files of a signed collect command: which ones the names mean is in the settings (collect.entries). Not
// compressed, so of long logs it sends a shorter end than the agent does.
class UPDRAFT_LEGACY_EXPORT Collector
{
public:
    struct Made
    {
        std::string code;
        std::string archive;
        std::string summary;
    }; // code: "" | nothing | too-large

    // `folder`: this client's own, which nothing is taken from: its key is there.
    Collector(Host& host, const Config::Collect& config, std::string folder)
        : m_host(host),
          m_config(config),
          m_folder(std::move(folder))
    {}

    std::string refusal(const fleet::Collect& c) const; // the agent's codes
    Made make(const fleet::Collect& collect, const std::string& command, const std::string& machine) const;

private:
    struct Found
    {
        std::string path;
        std::string name;
        std::int64_t size = 0;
        std::int64_t changed = 0;
    };

    struct Entry
    {
        std::string name;
        std::vector<Found> files;
        int skipped = 0;
    };

    Entry find(const std::string& name) const;
    void addFiles(const std::string& pattern, std::vector<Found>* files) const;         // that aren't among them yet
    static std::int64_t sizeWith(const std::vector<Entry>& entries, std::int64_t tail); // of the archive
    bundle::BundlePack::Entry packed(const Entry& entry, std::int64_t tail) const;
    std::int64_t tailFor(const std::vector<Entry>& entries,
                         std::int64_t room) const; // of each file; 0 = they don't fit at all
    bool read(const Found& f, std::int64_t tail, bundle::BundlePack::File* out) const;
    static std::string freeName(const std::string& name, const std::vector<bundle::BundlePack::File>& taken);

    Host& m_host;
    const Config::Collect& m_config;
    std::string m_folder;
};

} // namespace updraft::legacy
