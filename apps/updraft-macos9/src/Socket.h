// +--------------------------------------------------------------------------------------------------+
// | File:        Socket.h                                                                            |
// | Description: On a classic Mac, a TCP connection through MacTCP as a stream, which gives up on a  |
// |              silent server.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacTcp.h"

#include <array>
#include <cstring>
#include <Devices.h>
#include <Files.h>
#include <Memory.h>
#include <Resources.h>

namespace updraft::macos9
{

class Socket : public legacy::Stream
{
public:
    Socket(int patience, const MacTcp::Idle& idle)
        : m_patience(patience),
          m_idle(idle)
    {}

    ~Socket() override; // the driver must let go of m_buffer

    bool open(std::string* why);

    bool connect(std::uint32_t address, int port);

    std::ptrdiff_t read(char* to, std::size_t max) override;

    bool write(const char* from, std::size_t count) override;

    Ready ready() override;

    bool finish() override { return true; }

private:
    TCPiopb block(short what) const;

    OSErr order(short what)
    {
        TCPiopb piopb = block(what);

        return PBControlSync(reinterpret_cast<ParmBlkPtr>(&piopb));
    }

    // `p` and what it points at stay the driver's until it has answered. It should give up by itself, but Mac OS 9
    // waits for ever for a server that does not answer; ending the connection ends that.
    OSErr finish(TCPiopb& p);

    int m_patience;
    MacTcp::Idle m_idle;
    short m_driver = 0;
    StreamPtr m_stream = nullptr;
    std::array<char, 16 * 1024> m_buffer;
};

} // namespace updraft::macos9
