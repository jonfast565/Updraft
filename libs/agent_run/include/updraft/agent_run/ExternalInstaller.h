// +--------------------------------------------------------------------------------------------------+
// | File:        ExternalInstaller.h                                                                 |
// | Description: Runs a vendor installer the publisher described in the signed manifest.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Environment.h"
#include "updraft/model/InstallerSpec.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Runs a vendor installer the publisher described in the signed manifest. Nothing here trusts the file by itself: it is
// re-hashed against the manifest immediately before launch, started without a shell, in a scrubbed environment, with a
// time limit, and its exit code decides the outcome from the publisher's own lists of success and restart codes.
class UPDRAFT_AGENT_RUN_EXPORT ExternalInstaller
{
public:
    static constexpr std::size_t kMaxCapture = 1024 * 1024;

    struct Command
    {
        std::string program;
        std::vector<std::string> args;
    };

    // Where the application on a disk image goes.
    struct Applications
    {
        std::string folder;
        std::string area;          // a private folder for this product, on the same disk
        bool keepReplaced = false; // keep the application that was there, until the next time
    };

    struct Host
    {
        const std::atomic<bool>* cancel = nullptr;
        std::function<void(const std::string&)>
            line; // one line of the installer's output (called on the running thread)
        Applications apps;
    };

    // `os` is windows, macos or linux. Fails when the type cannot run there (an MSI on a Mac).
    static std::optional<Command> command(const InstallerSpec& spec, const std::string& file, const std::string& os,
                                          std::string* why);
    static ExternalResult run(const InstallerSpec& spec, const std::string& file, const std::string& sha256,
                              std::int64_t size, const std::string& os, const Host& host);
    // Checks the vendor signature the manifest declares. A signer that cannot be checked on this OS is a refusal, never
    // a pass.
    static bool verifySigner(const InstallerSpec::Signer& signer, const std::string& file, const std::string& os,
                             std::string* why);
    // Removes what an earlier run of `spec` installed. `file` is only needed (and re-hashed) when the uninstall
    // arguments use {file}.
    static ExternalResult uninstall(const InstallerSpec& spec, const std::string& file, const std::string& sha256,
                                    std::int64_t size, const std::string& os, const Host& host);
    static std::optional<Command> uninstallCommand(const InstallerSpec& spec, const std::string& file,
                                                   const std::string& os, std::string* why);
    static bool uninstallUsesFile(const InstallerSpec& spec);

    // Whether the installer stays in the cache after it ran: to uninstall it, or because it is itself the way back to
    // this version.
    static bool staysCached(const InstallerSpec& spec)
    {
        return spec.type == InstallerSpec::Type::Dmg || uninstallUsesFile(spec);
    }

    // Attended: re-verify, then start the installer detached with only its own `args` (its window is the point). The
    // outcome is the vendor's and the user's; `ok` only says it started.
    static ExternalResult launch(const InstallerSpec& spec, const std::string& file, const std::string& sha256,
                                 std::int64_t size, const std::string& os);
    static ExternalResult execute(const Command& cmd, const InstallerSpec& spec, const std::string& os,
                                  const Host& host);
    static base::Environment cleanEnvironment(const std::string& os);
    static std::string asWritten(const std::string& file, const std::string& os);
    static std::string expand(const std::string& arg, const std::string& file, const std::string& root);

private:
    static bool has(const std::vector<int>& codes, int c);
    static std::string sha256Of(const std::string& path, std::int64_t* size);
    static std::string lastLines(const std::string& output, std::size_t maxUnits);
    static std::string joined(const std::vector<std::string>& v);

    static bool matchesManifest(const std::string& file, const std::string& sha256, std::int64_t size);
    static void makeExecutable(const std::string& file);
    // Apple's installer goes by the name, and the cache calls every file .upkg: a second name for the file in `folder`.
    static std::string named(const std::string& file, const std::string& folder, const InstallerSpec& spec);
};

} // namespace updraft::agent
