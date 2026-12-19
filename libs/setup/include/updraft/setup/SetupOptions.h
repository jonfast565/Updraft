#pragma once
#include "updraft/setup/Export.h"
#include "updraft/uds/SystemContext.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::setup {

// `/PAGE.<page id>.<VAR>=value`: an answer bound to one custom page (checked against the script when it is loaded).
struct UPDRAFT_SETUP_EXPORT PageAnswer {
    std::string page, var, value;
};

struct UPDRAFT_SETUP_EXPORT SetupOptions {
    std::string package;        // .upkg path; empty = the package embedded in this executable
    // --sha256 HEX: the package must have this hash. Checked on a private copy, which is the only file read afterwards
    // (the agent passes the signed manifest's hash; an elevated relaunch passes the hash its parent saw).
    std::string expectedSha256;
    // Package signatures (updraft/package/PackageSignature.h). The trust anchor is the publisher key built into this
    // installer (CMake UPDRAFT_SETUP_PUBLIC_KEY) or, only when there is none, --public-key. With a key, an unsigned or
    // wrongly signed package is refused; with no key at all the package is not signature-checked.
    std::string publicKey;      // --public-key BASE64|FILE
    std::string signatureFile;  // --signature FILE (default: <package>.sig; an SFX uses the signature embedded in it)
    // Set only by embedders (the agent, updraft-swap): the hash comes from a signed manifest, which stands in for a
    // package signature. There is deliberately no command-line option for it (--sha256 does not count).
    std::string trustedSha256;
    std::string language;       // --lang xx or /LANG=xx; empty = the system locale
    std::vector<std::string> busyPaths;   // test hook (sandbox runs): these files behave as locked by a running program
    std::string instDir;        // /D=path or --dir
    std::map<std::string, std::string> vars;   // --set NAME=VALUE (answers for `Page custom` fields; the wizard fills the same map)
    std::vector<PageAnswer> pageAnswers;       // /PAGE.id.VAR=value
    std::vector<std::string> sections;         // --sections a,b
    bool sectionsGiven = false;
    bool silent = false;        // /S
    bool dryRun = false;        // --dry-run
    bool uninstall = false;     // --uninstall [DIR]
    std::string uninstallDir;
    std::string modifyDir;      // --modify DIR: change which sections are installed
    std::string repairDir;      // --repair DIR: install again with the recorded choices
    bool verbose = false;       // --verbose: silent runs print every step (the activity log) on stderr
    std::string logFile;        // --log
    std::string sandbox;        // --sandbox DIR (testing): all system locations below DIR
    bool allowForeignTarget = false;   // --allow-foreign-target (testing)
    bool elevated = false;      // --elevated: set by the relaunch helper, prevents relaunch loops
    bool help = false;
    std::string error;          // set by parse() on a usage error

    std::optional<uds::SystemContext> systemOverride;   // embedders (the agent) pass their own context
    uds::SystemContext system() const;

    // NSIS-style and GNU-style arguments: /S, /D=path (must be last), --silent, --dry-run, --log FILE, --package FILE,
    // --dir DIR, --sections a,b, --uninstall [DIR], --sandbox DIR, --help.
    static SetupOptions parse(const std::vector<std::string> &args);
    static std::string usage();
    // The publisher key built into this installer ("" = none).
    static std::string builtInPublicKey();
    // Which key to trust: the built-in one wins, and an installer that has one refuses a different --public-key.
    // `given` may be base64 text or a file holding it. Returns false with *err on a refusal or an unreadable key.
    static bool resolveTrustAnchor(const std::string &builtIn, const std::string &given, std::string *key, std::string *err);

private:
    class Parser;
};

} // namespace updraft::setup
