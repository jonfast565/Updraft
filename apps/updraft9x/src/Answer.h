// +--------------------------------------------------------------------------------------------------+
// | File:        Answer.h                                                                            |
// | Description: For old Windows, a server's answer to a web request read as a stream.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Request.h"
#include "updraft/stuffit/Stream.h"

#include <cstdlib>
#include <winhttp.h>
#include <memory>

namespace updraft::win9x
{

class Answer : public legacy::Stream
{
public:
    explicit Answer(std::unique_ptr<Request> r)
        : m_r(std::move(r))
    {}

    std::ptrdiff_t read(char* to, std::size_t max) override { return m_r->read(to, max); }

    bool write(const char*, std::size_t) override { return false; }

    bool finish() override { return true; }

private:
    std::unique_ptr<Request> m_r;
};

} // namespace updraft::win9x
