// +--------------------------------------------------------------------------------------------------+
// | File:        Limited.h                                                                           |
// | Description: A connection of a server that goes away after so many requests, whether each has a  |
// |              connection of its own or not.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <memory>
#include <string_view>
#include <utility>

// A connection of a server that goes away after so many requests, whether each has a connection of its own or not.
class Limited : public updraft::legacy::Stream
{
public:
    Limited(std::unique_ptr<updraft::legacy::Stream> in, int& left)
        : m_in(std::move(in)),
          m_left(left)
    {}

    std::ptrdiff_t read(char* to, std::size_t max) override { return m_in->read(to, max); }

    bool write(const char* from, std::size_t count) override
    {
        const std::string_view text(from, count);
        const bool asks = text.starts_with("POST ") || text.starts_with("GET ");

        return (!asks || m_left-- > 0) && m_in->write(from, count);
    }

    Ready ready() override { return m_in->ready(); }

    bool finish() override { return m_in->finish(); }

private:
    std::unique_ptr<updraft::legacy::Stream> m_in;
    int& m_left;
};
