#pragma once
#include "updraft/packager/Export.h"
#include "updraft/packager/Recipe.h"
#include "updraft/publish/ManifestBuilder.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::packager {

// Makes what a recipe says: a file agents install, on its own or as a signed release in an update folder.
class UPDRAFT_PACKAGER_EXPORT Packager {
public:
    struct Host {
        std::function<void(const std::string &)> step;   // what it is doing, in a few words
        std::function<bool()> cancelled;
    };
    struct Made {
        std::string error;                // "" when it worked
        bool there = false;               // nothing was made: a file with that name is there, and it may not be replaced
        std::vector<std::string> files;   // the package first; for a vendor's installer also its description
        std::string folder;               // where they are
        bool ok() const { return error.empty(); }
    };

    explicit Packager(Host host = {}) : m_host(std::move(host)) {}

    Made build(const Finding &found, const Recipe &recipe, const std::string &folder, bool replace = false) const;
    // Signs with the key in `keyFile` (or $UPDRAFT_SIGNING_KEY when it is empty), which is read now and not kept.
    Made release(const Finding &found, const Recipe &recipe, const std::string &updates, const std::string &keyFile, const std::string &notes = {}) const;

    static std::string fileName(const Finding &found, const Recipe &recipe);   // "acme-notes-2.1.0-windows-x64.msi"

private:
    std::string make(const Finding &found, const Recipe &recipe, const std::string &file) const;   // "" or why not
    std::string makePackage(const Finding &found, const Recipe &recipe, const std::string &file) const;
    std::string makeImage(const Finding &found, const Recipe &recipe, const std::string &file) const;
    static publish::ExternalInput described(const Finding &found, const Recipe &recipe, const std::string &file);
    static Made failed(std::string why);
    void step(const std::string &what) const { if (m_host.step) m_host.step(what); }

    Host m_host;
};

} // namespace updraft::packager
