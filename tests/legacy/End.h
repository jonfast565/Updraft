// +--------------------------------------------------------------------------------------------------+
// | File:        End.h                                                                               |
// | Description: The class End                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Pipe.h"
#include "updraft/stuffit/Stream.h"

#include <cstring>
#include <memory>

using namespace updraft;

class End : public legacy::Stream
{
public:
    End(std::shared_ptr<Pipe> pipe, int side)
        : m_pipe(std::move(pipe)),
          m_side(side)
    {}

    ~End() override { m_pipe->close(); }

    std::ptrdiff_t read(char* to, std::size_t max) override;

    bool write(const char* from, std::size_t count) override;

    bool finish() override { return true; }

private:
    std::shared_ptr<Pipe> m_pipe;
    int m_side;
};
