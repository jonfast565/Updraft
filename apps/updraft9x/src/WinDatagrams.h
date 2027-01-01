// +--------------------------------------------------------------------------------------------------+
// | File:        WinDatagrams.h                                                                      |
// | Description: Datagrams through Winsock 1.1.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Library.h"
#include "Winsock.h"
#include "updraft/legacy/Datagrams.h"

#include <winsock.h> // before windows.h, which would bring Winsock 2
#include <memory>
#include <string>
#include <windows.h>

namespace updraft::win9x
{

// Datagrams through Winsock 1.1.
class WinDatagrams : public legacy::Datagrams
{
public:
    static std::unique_ptr<legacy::Datagrams> open(Winsock::GoOn goOn); // null without a network

    ~WinDatagrams() override { m_w.closesocket(m_s); }

    WinDatagrams(const WinDatagrams&) = delete;
    WinDatagrams& operator=(const WinDatagrams&) = delete;

    bool shout(const std::string& text, int port) override;
    std::string next(int milliseconds) override;

private:
    WinDatagrams(const Library& w, SOCKET s, Winsock::GoOn goOn)
        : m_w(w),
          m_s(s),
          m_goOn(std::move(goOn))
    {}

    const Library& m_w;
    SOCKET m_s;
    Winsock::GoOn m_goOn;
};

} // namespace updraft::win9x
