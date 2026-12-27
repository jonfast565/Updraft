#pragma once
// The payload folder as `File`, `WizardIcon` and `Requires runtime /installer` read it at compile time.
#include "updraft/base/Json.h"
#include "updraft/base/Regex.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::uds
{

// File names with the rules Qt's file engine had: names read from the disk are valid UTF-8 with a leading byte order
// mark dropped, and NFC on macOS; names given to the disk are NFD on macOS. A name holding NUL is never on the disk.
class PayloadDisk
{
public:
    static std::string fromDisk(const std::filesystem::path& p);
    static std::optional<std::filesystem::path> toDisk(const std::string& name);
    static std::string canonical(const std::string& path); // "" when it does not exist
    static bool isFile(const std::string& path);           // a regular file, through links
    static bool isDir(const std::string& path);            // through links
    static bool isSymLink(const std::string& path);
    static bool ownerCanExecute(const std::string& path);
    static std::vector<std::string> list(const std::string& dir); // names of every entry but "." and ".."
    // Every entry below `dir` (not into linked folders), as `dir` + "/" + relative path.
    static void walk(const std::string& dir, std::vector<std::string>* out, int depth = 0);
};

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
