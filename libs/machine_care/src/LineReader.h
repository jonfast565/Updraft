// +--------------------------------------------------------------------------------------------------+
// | File:        LineReader.h                                                                        |
// | Description: Lines out of pieces; one that never ends is dropped, not kept.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/SystemTools.h"

namespace updraft::agent
{

// Lines out of pieces; one that never ends is dropped, not kept.
class LineReader
{
public:
    static constexpr std::size_t kLongest = 1024 * 1024;

    explicit LineReader(const SystemTools::Line& line)
        : m_line(line)
    {}

    void add(std::string_view piece);

private:
    const SystemTools::Line& m_line;
    std::string m_held;
    bool m_tooLong = false;
};

} // namespace updraft::agent
