// +--------------------------------------------------------------------------------------------------+
// | File:        Output.h                                                                            |
// | Description: Windows: one monitor that is part of the desktop, with its adapter and size.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Com.h"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wtsapi32.h>
#include <cmath>
#include <cstring>
#include <vector>

namespace updraft::desk
{

struct Output
{
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput1> output;
    DXGI_OUTPUT_DESC desc{};

    // Every monitor that is part of the desktop, in the system's order.
    static std::vector<Output> all();

    int width() const { return int(desc.DesktopCoordinates.right - desc.DesktopCoordinates.left); }

    int height() const { return int(desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top); }

private:
    static void addOf(const ComPtr<IDXGIAdapter1>& adapter, std::vector<Output>* out);
};

} // namespace updraft::desk
