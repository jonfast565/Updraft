// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxPackage.h                                                                      |
// | Description: The layout, the scripts and the two container formats (public so the tests' readers |
// |              can check them).                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileEntry.h"
#include "Spec.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace updraft::nativepkg
{

class RpmHeader;
struct RpmFiles;

// The layout, the scripts and the two container formats (public so the tests' readers can check them).
class LinuxPackage
{
public:
    // The command line that installs silently with the given answers; the same for pkg, deb and rpm.
    //   sets: NAME=VALUE ; sections: comma list or empty
    static std::vector<std::string> silentSetupArguments(const std::vector<std::string>& sets,
                                                         const std::string& sections);
    // "1.2.0-beta.1" -> "1.2.0~beta.1" (sorts before 1.2.0 in dpkg and rpm); other '-' become '.'
    static std::string nativeVersion(const std::string& semver);
    // Debian package names: lowercase letters, digits, '+', '-', '.', at least two characters, starting with a letter
    // or digit
    static std::string debianName(const std::string& product);
    static std::string setupDirFor(const std::string& product); // /usr/lib/updraft/setup/<product>
    static std::vector<FileEntry> payloadFiles(const Spec& s);  // directories first, sorted by path
    static std::string postInstallBody(const Spec& s);          // shell commands (no shebang)
    static std::string preRemoveBody(const Spec& s);            // shell commands, run only when the product is removed

    static std::string buildDeb(const Spec& s, std::string* error);
    static std::string buildRpm(const Spec& spec, std::string* error);

private:
    static std::string padRight(std::string v, std::size_t n, char fill);
    static std::string field(const std::string& v, std::size_t n);
    static std::uint32_t crc32Of(const std::string& d);
    static std::string le(std::uint32_t v, int n);
    static std::string gzipStored(const std::string& data);

    static std::string scriptPreamble(const Spec& s);
    static std::vector<FileEntry> controlFiles(const Spec& s, const std::vector<FileEntry>& files); // of a .deb
    static bool tarOf(const std::vector<FileEntry>& files, const std::string& prefix, std::string* tar,
                      std::string* error);
    static std::string arMember(const std::string& name, const std::string& data);
    static const char* dashesFor(unsigned char byte); // for one byte of a character that is not ASCII

    static void addAbout(RpmHeader* header, const Spec& spec, std::uint32_t size);
    static void addScripts(RpmHeader* header, const Spec& spec);
    static void addFiles(RpmHeader* header, const RpmFiles& files);
    static void addPayload(RpmHeader* header, const std::string& payload);
    static void addRelations(RpmHeader* header, const std::string& name, const std::string& version);
    static std::string rpmSignature(const std::string& header, const std::string& payload, std::uint32_t unpackedSize);
    static std::string rpmLead(const std::string& package, const std::string& arch);
};

} // namespace updraft::nativepkg
