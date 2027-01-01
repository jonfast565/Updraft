#include "updraft/results/RefusalWords.h"

#include "updraft/files/CodeWords.h"

#include <map>

namespace updraft::results
{

std::string RefusalWords::of(const std::string& code)
{
    static const std::map<std::string, std::string> words
    {
        {
            "unknown-key",
            "approved by a key the machine does not trust"
        },
        {
            "bad-signature",
            "a signature is not genuine"
        },
        {
            "not-allowed",
            "that account may not approve this"
        },
        {
            "not-granted",
            "nobody has allowed this software"
        },
        {
            "not-listed",
            "not on its owner's list"
        },
        {
            "cosign-missing",
            "second approval missing"
        },
        {
            "serial-ahead",
            "serial too far ahead"
        },
        {
            "certificate-ended",
            "the approver's certificate has ended"
        },
        {
            "clock-wrong",
            "the machine's clock is wrong"
        },
        {
            "no-trust-file",
            "the machine has no trust file yet"
        },
        {
            "clear-text",
            "it was not encrypted"
        },
        {
            "sealed-key",
            "the machine can't open it"
        },
        {
            "script",
            "its agent is too old for this script"
        },
        {
            "scripts-off",
            "scripts are off there"
        },
        {
            "interpreter",
            "this language is off there"
        },
        {
            "packages-off",
            "system packages are off there"
        },
        {
            "remove-off",
            "removing packages is off there"
        },
        {
            "upgrade-off",
            "upgrading packages is off there"
        },
        {
            "os-updates-off",
            "system updates are off there"
        },
        {
            "hold-off",
            "holding updates is off there"
        },
        {
            "snapshots-off",
            "snapshots are off there"
        },
        {
            "vms-off",
            "virtual machines are off there"
        },
        {
            "pictures-off",
            "pictures are off there"
        },
        {
            "downloads-off",
            "downloads are off there"
        },
        {
            "collect-off",
            "collecting files is off there"
        },
        {
            "restart-off",
            "restarting is off there"
        },
        {
            "wake-off",
            "waking others is off there"
        },
        {
            "desktop-off",
            "screen sharing is off there"
        },
        {
            "control-off",
            "controlling the screen is off there"
        },
        {
            "macros-off",
            "macros are off there"
        },
        {
            "terminal-off",
            "terminals are off there"
        },
        {
            "manage-off",
            "looking at services and logs is off there"
        },
        {
            "manage-control-off",
            "controlling services is off there"
        },
        {
            "vendor-off",
            "vendors' installers are off there"
        },
        {
            "netboot-off",
            "network boot is off there"
        },
        {
            "boot-helper",
            "its boot helper is missing or doesn't answer"
        },
        {
            "messages-off",
            "messages are off there"
        },
        {
            "accounts-off",
            "changing accounts is off there"
        },
        {
            "automation-off",
            "commands no person approved are off there"
        },
        {
            "no-account",
            "it has no such account"
        },
        {
            "system-account",
            "the system's own account stays as it is"
        },
        {
            "own-account",
            "the agent runs as that account"
        },
        {
            "last-admin",
            "no administrator would be left"
        },
        {
            "rights-ending",
            "its time as administrator is just ending"
        },
        {
            "account-locked",
            "that account is locked"
        },
        {
            "admin-unknown",
            "it can't tell whether that account is an administrator"
        },
        {
            "sudo-rules",
            "a sudo rule of its own gives that right"
        },
        {
            "no-admin-group",
            "it has no group of administrators"
        },
        {
            "not-changed",
            "the system did not change it"
        },
        {
            "domain-controller",
            "it is a domain controller"
        },
        {
            "commands-off",
            "commands are off there"
        },
        {
            "too-many",
            "it holds as many as it can"
        },
        {
            "hypervisor-off",
            "that hypervisor is off there"
        },
        {
            "copy-off",
            "copying any VM is off there"
        },
        {
            "pinned",
            "the policy decides that package's version"
        },
        {
            "takes-along",
            "other packages would go along"
        },
        {
            "output",
            "its package manager's answer was not understood"
        },
        {
            "held-here",
            "somebody holds that package there"
        },
        {
            "no-holds",
            "its package manager can't hold a version yet"
        }
    };

    const auto found = words.find(code);
    if (found != words.end())
    {
        return found->second;
    }

    const std::string aboutFiles = files::CodeWords::of(code); // a sentence, and it comes into brackets

    return aboutFiles.empty() ? code : aboutFiles.substr(0, aboutFiles.find_last_not_of('.') + 1);
}

} // namespace updraft::results
