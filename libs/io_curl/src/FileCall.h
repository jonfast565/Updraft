// +--------------------------------------------------------------------------------------------------+
// | File:        FileCall.h                                                                          |
// | Description: A file: URL, read in chunks on the loop: 200 with the bytes, 404 when it is not a   |
// |              regular file, 403 when it cannot be opened.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"
#include "updraft/io/Scheduler.h"

#include <fstream>
#include <memory>

namespace updraft::io
{

// A file: URL, read in chunks on the loop: 200 with the bytes, 404 when it is not a regular file, 403 when it cannot
// be opened. Push and pull mode as for HTTP; abort() ends it silently.
class FileCall final : public HttpCall, public std::enable_shared_from_this<FileCall>
{
public:
    static std::shared_ptr<FileCall> start(Scheduler& loop, HttpRequest request, HttpClient::Handlers h);
    static std::string pathOf(const std::string& url); // "file:///a%20b" -> "/a b"

    void abort() override { m_done = true; }

    std::size_t available() const override { return m_buf.size(); }

    std::string read(std::size_t maxBytes) override;

    bool timedOut() const override { return false; }

private:
    FileCall(Scheduler& loop, HttpRequest r, HttpClient::Handlers h)
        : m_loop(loop),
          m_req(std::move(r)),
          m_h(std::move(h))
    {}

    void begin();
    void pump();
    void finish(const base::Error* e);

    Scheduler& m_loop;
    HttpRequest m_req;
    HttpClient::Handlers m_h;
    std::ifstream m_in;
    std::string m_buf; // pull mode: read from the file, not yet by the caller
    bool m_done = false;
    bool m_eof = false;
    bool m_pumping = false;
};

} // namespace updraft::io
