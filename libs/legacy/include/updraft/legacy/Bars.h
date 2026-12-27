// +--------------------------------------------------------------------------------------------------+
// | File:        Bars.h                                                                              |
// | Description: What a window shows of the work: a bar for the package of the moment, and one for   |
// |              all of them when there are several.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Step.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// What a window shows of the work: a bar for the package of the moment, and one for all of them when there are several.
class UPDRAFT_LEGACY_EXPORT Bars
{
public:
    // Each returns true when something is new.
    bool working(const std::string& what); // "" = the same as before
    bool progress(int percent);

    void step(const Step& step) { m_step = step; }

    const std::string& text() const { return m_text; }

    int percent() const { return m_percent; } // of 100, -1 = nobody knows

    bool several() const { return m_step.of > 1; }

    int all() const;          // of all packages, of 100
    std::string said() const; // "Installing Fonts 2.0 (2 of 5)... 42%"

    std::string ini() const;
    static std::optional<Bars> read(std::string_view ini); // only a whole one: somebody may be writing it right now

    bool operator==(const Bars& o) const { return ini() == o.ini(); }

private:
    std::string m_text;
    int m_percent = -1;
    Step m_step;
};

} // namespace updraft::legacy
