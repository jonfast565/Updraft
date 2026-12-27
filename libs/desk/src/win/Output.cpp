#include "Output.h"

#include "Com.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstring>
#include <vector>

namespace updraft::desk
{

std::vector<Output> Output::all()
{
    std::vector<Output> out;
    ComPtr<IDXGIFactory1> factory;

    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        return out;
    }

    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, adapter.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++a)
    {
        addOf(adapter, &out);
    }

    return out;
}

void Output::addOf(const ComPtr<IDXGIAdapter1>& adapter, std::vector<Output>* out)
{
    ComPtr<IDXGIOutput> raw;
    for (UINT i = 0; adapter->EnumOutputs(i, raw.ReleaseAndGetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++i)
    {
        Output output;
        output.adapter = adapter;

        if (FAILED(raw.As(&output.output)) || FAILED(raw->GetDesc(&output.desc)) || !output.desc.AttachedToDesktop)
        {
            continue;
        }

        out->push_back(output);
    }
}

} // namespace updraft::desk
