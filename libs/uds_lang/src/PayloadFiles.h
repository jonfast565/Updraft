// +--------------------------------------------------------------------------------------------------+
// | File:        PayloadFiles.h                                                                      |
// | Description: `File [/r] [/x PATTERN]...                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Regex.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// The payload folder as `File`, `WizardIcon` and `Requires runtime /installer` read it at compile time.
namespace updraft::uds
{

// `File [/r] [/x PATTERN]... [/oname=NAME] SOURCE...`: the payload entries the sources pick, as the instruction data.
class PayloadFiles
{
public:
    struct Request
    {
        std::vector<std::string> sources; // cleaned, payload-relative; the last part may be a wildcard
        bool recursive = false;
        std::vector<std::string> excludes; // wildcards against the payload-relative path and the file name
        std::string oname;                 // a single file's destination name
    };

    // false with `*error` set when a source matches nothing, leaves the payload, or two map to one destination.
    static bool resolve(const std::string& payloadDir, const Request& request, base::Json::Array* out,
                        std::string* error);

private:
    struct Utf16Less
    {
        bool operator()(const std::string& a, const std::string& b) const;
    };

    PayloadFiles(std::string root, const Request& request);
    bool source(const std::string& pattern);
    bool entry(const std::string& parentRel, const std::string& parentAbs, const std::string& name, int* matches);
    bool folder(const std::string& relFromRoot, const std::string& abs, const std::string& name);
    bool addFile(const std::string& abs, const std::string& dest);
    bool excluded(const std::string& rel) const;
    bool fail(std::string why);

    std::string m_root;
    const Request& m_request;
    std::vector<std::optional<base::Regex>> m_excludes;
    std::map<std::string, base::Json, Utf16Less> m_byDest;
    std::string m_error;
};

} // namespace updraft::uds
