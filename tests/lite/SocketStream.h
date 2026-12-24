#pragma once
// A connection of the small client on a real socket, and what went over it.
#include "Sockets.h"
#include "updraft/lite/Host.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace updraft::test {

class SocketStream : public lite::Stream {
public:
    explicit SocketStream(std::string *tap = nullptr) : m_tap(tap) {}
    bool open(const std::string &server, int port)
    {
        m_s.connectToHost(server, std::uint16_t(port));
        return m_s.waitForConnected(5000);
    }
    std::ptrdiff_t read(char *to, std::size_t max) override
    {
        if (m_have.empty()) {
            if (!m_s.waitForReadyRead(5000)) return 0;
            m_have = m_s.readAll();
            if (m_tap) *m_tap += m_have;
        }
        const std::size_t n = std::min(max, m_have.size());
        m_have.copy(to, n);
        m_have.erase(0, n);
        return std::ptrdiff_t(n);
    }
    bool write(const char *from, std::size_t count) override
    {
        if (m_tap) m_tap->append(from, count);
        m_s.write(std::string(from, count));
        return true;
    }
    bool finish() override { return true; }

    static std::unique_ptr<lite::Stream> to(const std::string &server, int port, std::string *why, std::string *tap = nullptr)
    {
        auto s = std::make_unique<SocketStream>(tap);
        if (s->open(server, port)) return s;
        *why = "nobody answers";
        return nullptr;
    }

private:
    TcpSocket m_s;
    std::string m_have;
    std::string *m_tap;
};

} // namespace updraft::test
