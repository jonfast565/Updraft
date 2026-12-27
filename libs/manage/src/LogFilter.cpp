#include "updraft/manage/LogFilter.h"

#include "updraft/base/Text.h"
#include "updraft/manage/Limits.h"
#include "updraft/manage/LogLine.h"

namespace updraft::manage
{

using base::Text;

bool LogFilter::valid() const
{
    const auto plain = [](const std::string& s)
    {
        return s.size() <= Limits::kName && Limits::cut(s, Limits::kName) == s;
    };

    return minutes >= 1 && minutes <= kMaxMinutes && most >= 1 && most <= kMost && plain(source) && plain(text);
}

bool LogFilter::matches(const LogLine& l, std::string_view also) const
{
    if (l.level > level)
    {
        return false;
    }

    const std::string want = Text::lowerUnicode(source);
    if (!want.empty() && Text::lowerUnicode(l.source) != want && Text::lowerUnicode(also) != want)
    {
        return false;
    }

    return text.empty() || Text::contains(Text::lowerUnicode(l.text), Text::lowerUnicode(text));
}

} // namespace updraft::manage
