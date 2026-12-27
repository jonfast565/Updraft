// Native Windows registry backend. Compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows (see CMakeLists).
// Not verified on Windows since its move to std C++.
#include "JournaledFile.h"
#include "LaunchServices.h"
#include "NativeRegistry.h"
#include "Platform.h"
#include "Reg.h"
#include "SystemCommand.h"
#include "WindowsShell.h"
#include "updraft/base/Text.h"

#include <cstring>
#include <windows.h>

namespace updraft::uds
{

std::unique_ptr<RegistryStore> openNativeRegistry(std::string*)
{
    return std::make_unique<NativeRegistry>();
}

} // namespace updraft::uds
