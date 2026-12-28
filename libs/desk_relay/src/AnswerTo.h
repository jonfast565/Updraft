// +--------------------------------------------------------------------------------------------------+
// | File:        AnswerTo.h                                                                          |
// | Description: The answer to somebody who did not come with an HTTP request of their own.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Responder.h"

#include <cstdlib>
#include <utility>

namespace updraft::desk_relay
{

// The answer to somebody who did not come with an HTTP request of their own.
class AnswerTo final : public http::Responder::Connection
{
public:
    using Done = std::function<void(int, const std::string&)>;

    explicit AnswerTo(Done done)
        : m_done(std::move(done))
    {}

    ~AnswerTo() override { tell(503, {}); }

    void write(std::string bytes) override
    {
        const std::size_t code = bytes.find(' ');
        const std::size_t body = bytes.find("\r\n\r\n");
        const bool whole = code != std::string::npos && body != std::string::npos;

        tell(whole ? std::atoi(bytes.c_str() + code) : 500, whole ? bytes.substr(body + 4) : std::string());
    }

    void abort() override { tell(503, {}); }

    bool open() const override { return m_done != nullptr; }

private:
    void tell(int status, const std::string& body)
    {
        if (const Done done = std::exchange(m_done, nullptr))
        {
            done(status, body);
        }
    }

    Done m_done;
};

} // namespace updraft::desk_relay
