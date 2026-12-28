#include "Api.h"

#include "SystemDll.h"

namespace updraft::win9x
{

Api::Api()
{
    const char* dll = "advapi32.dll";

    m_ok = SystemDll::find(open, dll, "RegOpenKeyExA") && SystemDll::find(create, dll, "RegCreateKeyExA") &&
           SystemDll::find(close, dll, "RegCloseKey") && SystemDll::find(query, dll, "RegQueryValueExA") &&
           SystemDll::find(set, dll, "RegSetValueExA") && SystemDll::find(deleteValue, dll, "RegDeleteValueA") &&
           SystemDll::find(deleteKey, dll, "RegDeleteKeyA") && SystemDll::find(value, dll, "RegEnumValueA") &&
           SystemDll::find(key, dll, "RegEnumKeyExA");
}

} // namespace updraft::win9x
