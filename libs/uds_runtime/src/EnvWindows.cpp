// Persistent environment changes for Windows-targeted scripts: PATH entries and variables live in HKCU\Environment
// (user) or the Session Manager\Environment key (system), as the shell expects. Every write is journaled like any
// other registry change, so rollback and uninstall are exact. Runs against the sandbox registry store, or the real
// registry in UPDRAFT_WINDOWS_SUPPORT builds (unverified).
#include "Platform.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"
#include "WindowsRegistryEnvBackend.h"

namespace updraft::uds
{

std::unique_ptr<EnvBackend> makeWindowsEnvBackend()
{
    return std::make_unique<WindowsRegistryEnvBackend>();
}

} // namespace updraft::uds
