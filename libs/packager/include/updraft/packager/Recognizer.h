// +--------------------------------------------------------------------------------------------------+
// | File:        Recognizer.h                                                                        |
// | Description: Works out what a file or folder is.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager/Export.h"
#include "updraft/packager/Finding.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::plain_setup
{

struct SetupList;

}

namespace updraft::packager
{

struct SetupMaker;

// Works out what a file or folder is. It opens what holds something else (an archive, a disk image) and goes on with
// that. No program or script of it is started.
class UPDRAFT_PACKAGER_EXPORT Recognizer
{
public:
    explicit Recognizer(std::function<bool()> cancelled = {})
        : m_cancelled(std::move(cancelled))
    {}

    // Nothing, and why in a sentence, when it cannot be packaged at all.
    std::optional<Finding> look(const std::string& path, std::string* why) const;

private:
    // What a file with such an ending is.
    struct Known
    {
        Finding::Kind kind;
        const char* what;
        std::vector<std::string> systems;
        std::vector<std::string> old;
    };

    static std::string endingOf(const std::string& path);
    static std::string tooMuch(const std::string& folder);

    std::optional<Finding> lookAt(const std::string& path, int depth, std::string* why) const;
    std::optional<Finding> file(const std::string& path, int depth, std::string* why) const;
    std::optional<Finding> folder(const std::string& path, std::string* why) const;
    std::optional<Finding> archive(const std::string& path, int depth, std::string* why) const;
    std::optional<Finding> diskImage(const std::string& path, int depth, std::string* why) const;
#ifdef __APPLE__
    static std::optional<Finding> ofDiskImage(std::optional<Finding> finding,
                                              const std::string& path); // an application on it: the image is published
#endif
    std::optional<Finding> application(const std::string& path, std::string* why) const;
    std::optional<Finding> updraftPackage(const std::string& path, std::string* why) const;
    static Finding installer(const std::string& path, InstallerSpec::Type type);
    static std::optional<Finding> program(const std::string& path);
    static Finding ownSetup(const std::string& path, const plain_setup::SetupList& list);
    static Finding wrapped(const std::string& path, const SetupMaker& maker);
    static std::vector<std::string> platformsOf(const Program& program);
    static std::optional<Finding> byEnding(const std::string& path, const std::string& ending);
    static const std::map<std::string, Known>& knownEndings();

    static Finding named(Finding::Kind kind, const std::string& what, const std::string& path);
    static void describeApplication(Finding* f, const std::string& app);
    static std::vector<std::string> startersIn(const std::string& folder);

    std::function<bool()> m_cancelled;
};

} // namespace updraft::packager
