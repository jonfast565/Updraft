// +--------------------------------------------------------------------------------------------------+
// | File:        Cable.h                                                                             |
// | Description: A connection with a cable that can be pulled: then nothing goes through it any      |
// |              more, as when the network is gone.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/stuffit/Stream.h"

#include <memory>
#include <utility>

namespace updraft::test
{

// A connection with a cable that can be pulled: then nothing goes through it any more, as when the network is gone.
class Cable : public legacy::Stream
{
public:
    Cable(std::unique_ptr<legacy::Stream> in, std::shared_ptr<const bool> plugged)
        : m_in(std::move(in)),
          m_plugged(std::move(plugged))
    {}

    std::ptrdiff_t read(char* to, std::size_t max) override { return *m_plugged ? m_in->read(to, max) : -1; }

    bool write(const char* from, std::size_t count) override { return *m_plugged && m_in->write(from, count); }

    Ready ready() override { return *m_plugged ? m_in->ready() : Ready::Yes; }

    bool finish() override { return m_in->finish(); }

private:
    std::unique_ptr<legacy::Stream> m_in;
    std::shared_ptr<const bool> m_plugged;
};

} // namespace updraft::test
