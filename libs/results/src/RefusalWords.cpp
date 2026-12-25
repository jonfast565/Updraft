#include "updraft/results/RefusalWords.h"

#include <map>

namespace updraft::results {

std::string RefusalWords::of(const std::string &code)
{
    static const std::map<std::string, std::string> words{
        {"unknown-key", "signed by a key the machine does not trust"}, {"bad-signature", "a signature is not genuine"},
        {"not-allowed", "that account may not sign this"}, {"not-granted", "nobody has allowed this software"}, {"not-listed", "not on its owner's list"},
        {"cosign-missing", "second signature missing"}, {"serial-ahead", "serial too far ahead"},
        {"certificate-ended", "the signer's certificate has ended"}, {"clock-wrong", "the machine's clock is wrong"}, {"no-trust-file", "the machine has no trust file yet"},
        {"clear-text", "it was not encrypted"}, {"sealed-key", "the machine can't open it"}, {"script", "its agent is too old for this script"},
        {"scripts-off", "scripts are off there"}, {"interpreter", "this language is off there"}, {"packages-off", "system packages are off there"}, {"remove-off", "removing packages is off there"},
        {"upgrade-off", "upgrading packages is off there"}, {"os-updates-off", "system updates are off there"}, {"hold-off", "holding updates is off there"}, {"snapshots-off", "snapshots are off there"}, {"vms-off", "virtual machines are off there"},
        {"pictures-off", "pictures are off there"}, {"downloads-off", "downloads are off there"}, {"collect-off", "collecting files is off there"}, {"restart-off", "restarting is off there"},
        {"wake-off", "waking others is off there"}, {"desktop-off", "screen sharing is off there"}, {"control-off", "controlling the screen is off there"}, {"macros-off", "macros are off there"},
        {"terminal-off", "terminals are off there"}, {"vendor-off", "vendors' installers are off there"}, {"netboot-off", "network boot is off there"}, {"messages-off", "messages are off there"}, {"commands-off", "commands are off there"}, {"too-many", "it holds as many as it can"}, {"hypervisor-off", "that hypervisor is off there"}, {"copy-off", "copying any VM is off there"}};
    const auto found = words.find(code);
    return found == words.end() ? code : found->second;
}

} // namespace updraft::results
