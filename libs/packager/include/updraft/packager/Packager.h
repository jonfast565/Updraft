// +--------------------------------------------------------------------------------------------------+
// | File:        Packager.h                                                                          |
// | Description: Makes what a recipe says: a file agents install, on its own or as a signed release  |
// |              in an update folder.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager/Export.h"
#include "updraft/packager/Recipe.h"
#include "updraft/publish/ExternalInput.h"
#include "updraft/publish/ManifestInput.h"
#include "updraft/publish/ServerPublisher.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::packager
{

// Makes what a recipe says: a file agents install, on its own or as a signed release in an update folder.
class UPDRAFT_PACKAGER_EXPORT Packager
{
public:
    struct Host
    {
        std::function<void(const std::string&)> step; // what it is doing, in a few words
        std::function<bool()> cancelled;
        std::function<void(double)> part; // how far that step is, 0 to 1; not told for every step
    };

    struct Made
    {
        std::string error;              // "" when it worked
        bool there = false;             // nothing was made: a file with that name is there, and it may not be replaced
        std::vector<std::string> files; // the package first; for a vendor's installer also its description
        std::string folder;             // where they are

        bool ok() const { return error.empty(); }
    };

    explicit Packager(Host host = {})
        : m_host(std::move(host))
    {}

    Made build(const Finding& found, const Recipe& recipe, const std::string& folder, bool replace = false) const;
    // The same as exactly this file, which is replaced; without a description.
    Made save(const Finding& found, const Recipe& recipe, const std::string& file) const;
    // Signs with `key`, an Ed25519 secret key (keys::ApprovalKey); nothing of it is kept.
    Made release(const Finding& found, const Recipe& recipe, const std::string& updates, const std::string& key,
                 const std::string& notes = {}) const;

    // The same into the update folder of a fleet server. Stopped or cancelled, the next try goes on where it was.
    // `folder` stays "".
    Made toServer(const Finding& found, const Recipe& recipe, const publish::ServerPublisher::Place& to,
                  const std::string& key, const std::string& notes = {}) const;

    // Why nothing can be saved in `folder`, "" when it can. It need not be there yet.
    static std::string folderProblem(const std::string& folder);

    static std::string fileName(const Finding& found, const Recipe& recipe); // "acme-notes-2.1.0-windows-x64.msi"

private:
    std::string make(const Finding& found, const Recipe& recipe, const std::string& file) const; // "" or why not
    std::string makeIn(const std::string& folder, const Finding& found, const Recipe& recipe, const std::string& notes,
                       publish::ManifestInput* in, std::string* file) const; // the same
    std::string makePackage(const Finding& found, const Recipe& recipe, const std::string& file) const;
    std::string makeImage(const Finding& found, const Recipe& recipe, const std::string& file) const;
    std::string makeBare(const Finding& found, const Recipe& recipe, const std::string& file) const;
    std::string sealed(const Finding& found, const Recipe& recipe) const; // the application, if it has to be
    static std::string signedImage(const Recipe& recipe, const std::string& image);
    static publish::ExternalInput described(const Finding& found, const Recipe& recipe, const std::string& file);
    static Made failed(std::string why);

    bool stopped() const { return m_host.cancelled && m_host.cancelled(); }

    bool went(std::int64_t done, std::int64_t total, int* percent) const; // false: stop

    void step(const std::string& what) const
    {
        if (m_host.step)
        {
            m_host.step(what);
        }
    }

    Host m_host;
};

} // namespace updraft::packager
