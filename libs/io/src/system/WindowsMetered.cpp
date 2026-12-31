#include "WindowsMetered.h"

#include <windows.h>
#include <netlistmgr.h>

namespace updraft::io
{

Metered::State WindowsMetered::state()
{
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool mine = SUCCEEDED(init); // RPC_E_CHANGED_MODE: the thread has COM already, use it
    Metered::State state = Metered::State::Unknown;

    INetworkCostManager* mgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager, nullptr, CLSCTX_ALL, IID_INetworkCostManager,
                                   reinterpret_cast<void**>(&mgr))))
    {
        DWORD cost = 0;
        if (SUCCEEDED(mgr->GetCost(&cost, nullptr)))
        {
            state = Metered::fromWindowsCost(cost);
        }

        mgr->Release();
    }

    if (mine)
    {
        CoUninitialize();
    }

    return state;
}

} // namespace updraft::io
