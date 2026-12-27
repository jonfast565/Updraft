#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Native Linux packages around the setup program, plus what they share with the macOS .pkg.
//   deb PKG.upkg -o acme.deb --stub updraft-setup   a Debian package; its post-install script runs the setup silently
//   rpm PKG.upkg -o acme.rpm --stub updraft-setup   the same as an RPM
// Both are written by this program (no dpkg-deb / rpmbuild needed, so they can be made on any OS). The layout is the
// one the macOS .pkg uses: the setup program and the .upkg sit in a fixed place and a script runs them with /S.
int cmdDeb(const std::vector<std::string>& args);
int cmdRpm(const std::vector<std::string>& args);

namespace updraft::nativepkg
{

struct FileEntry
{
    std::string path; // absolute, e.g. /usr/lib/updraft/setup/acme/setup.upkg
    int mode = 0644;
    std::string data;
    bool dir = false;
};

struct Spec
{
    std::string product, name, version, description, maintainer;
    std::string arch; // "amd64"/"arm64" for deb, "x86_64"/"aarch64" for rpm
    std::string stub, upkg, signature, agentConfig;
    std::vector<std::string> sets;
    std::string sections;
    std::string instDir; // where the setup installs (for removal); empty = no removal hook
};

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
    // Debian package names: lowercase letters, digits, '+', '-', '.', at least two characters, starting with a letter or digit
    static std::string debianName(const std::string& product);
    static std::string setupDirFor(const std::string& product); // /usr/lib/updraft/setup/<product>
    static std::vector<FileEntry> payloadFiles(const Spec& s);  // directories first, sorted by path
    static std::string postInstallBody(const Spec& s);          // shell commands (no shebang)
    static std::string preRemoveBody(const Spec& s);            // shell commands, run only when the product is removed

    static std::string buildDeb(const Spec& s, std::string* error);
    static std::string buildRpm(const Spec& s, std::string* error);

private:
    static std::string scriptPreamble(const Spec& s);
    static bool tarOf(const std::vector<FileEntry>& files, const std::string& prefix, std::string* tar,
                      std::string* error);
    static std::string arMember(const std::string& name, const std::string& data);
};

} // namespace updraft::nativepkg
