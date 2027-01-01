// +--------------------------------------------------------------------------------------------------+
// | File:        MacDatagrams.h                                                                      |
// | Description: Datagrams through the MacTCP driver.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacTcp.h"
#include "UdpBlock.h"
#include "updraft/legacy/Datagrams.h"

#include <array>
#include <memory>
#include <string>

namespace updraft::macos9
{

// Datagrams through the MacTCP driver. As with connections, everything is asked for without waiting.
class MacDatagrams : public legacy::Datagrams
{
public:
    static std::unique_ptr<legacy::Datagrams> open(const MacTcp::Idle& idle); // null without a network

    ~MacDatagrams() override; // the driver must let go of m_buffer
    MacDatagrams(const MacDatagrams&) = delete;
    MacDatagrams& operator=(const MacDatagrams&) = delete;

    bool shout(const std::string& text, int port) override;
    std::string next(int milliseconds) override;

private:
    explicit MacDatagrams(const MacTcp::Idle& idle)
        : m_idle(idle)
    {}

    bool create();
    UdpBlock block(short what) const;
    short finish(UdpBlock& p) const; // the driver gives up by itself

    MacTcp::Idle m_idle;
    short m_driver = 0;
    void* m_stream = nullptr;
    std::array<char, 8 * 1024> m_buffer;
};

} // namespace updraft::macos9
