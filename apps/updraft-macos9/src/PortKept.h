// +--------------------------------------------------------------------------------------------------+
// | File:        PortKept.h                                                                          |
// | Description: On a classic Mac, remembers the current drawing port and puts it back at the end of |
// |              a scope.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Events.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Files.h>
#include <LowMem.h>

namespace updraft::macos9
{

class PortKept
{
public:
    PortKept() { GetPort(&m_before); }

    ~PortKept() { SetPort(m_before); }

    PortKept(const PortKept&) = delete;
    PortKept& operator=(const PortKept&) = delete;

private:
    GrafPtr m_before = nullptr;
};

} // namespace updraft::macos9
