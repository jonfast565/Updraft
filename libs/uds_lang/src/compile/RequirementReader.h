// +--------------------------------------------------------------------------------------------------+
// | File:        RequirementReader.h                                                                 |
// | Description: `Requires`: what a computer must have before anything of the package is installed.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LineReader.h"
#include "updraft/uds/RequirementIR.h"

#include <string>
#include <vector>

namespace updraft::uds
{

// `Requires`: what a computer must have before anything of the package is installed.
class RequirementReader : public LineReader
{
public:
    explicit RequirementReader(ScriptUnit& unit)
        : LineReader(unit)
    {}

    // Requires os "windows>=10.0.19041" ["macos>=12"]...       any of them
    // Requires desktop
    // Requires diskspace 500MB [/dir "$INSTDIR"]
    // Requires memory 4GB
    // Requires runtime NAME ["version"] [/installer "payload/path"] [/args "..."] [/detect "cmd"]
    // Requires command "name[>=version]" [/detect "cmd"]
    // Requires check Function                                 read-only, like a page's /validate
    void read(const Line& l, const Words& t);
    void finish(); // which format it needs, and whether its section exists

private:
    bool requiresFlags(const Line& l, const Words& t, RequirementIR* r, std::vector<std::string>* pos);
    bool requiresOs(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);
    bool requiresDesktop(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);
    bool requiresDiskSpace(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);
    bool requiredBytes(const Line& l, const std::vector<std::string>& pos, RequirementIR* r);
    bool requiresRuntime(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);
    // Absolute here, as QDir judged it: '/', a Qt resource path (":x"), and on Windows a drive ("c:/x", "c:x"), which
    // a path joined onto the payload folder would replace.
    static bool outsidePayload(const std::string& clean);
    bool payloadInstaller(const Line& l, RequirementIR* r);
    bool requiresCommand(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r);
    bool requiresCheck(const Line& l, const Words& t, const std::vector<std::string>& pos, RequirementIR* r);

    bool requiresMemory(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
    {
        return requiredBytes(l, pos, r);
    }

    void checkSection(const RequirementIR& r);
};

} // namespace updraft::uds
