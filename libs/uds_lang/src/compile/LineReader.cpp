#include "LineReader.h"

#include "../Names.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

namespace updraft::uds
{

void LineReader::diag(const Line& l, int col, const std::string& msg)
{
    m_unit.diags.push_back(m_unit.make(l.file, l.line, col + l.colOffset, Diagnostic::Severity::Error, msg));
}

bool LineReader::varKnown(const std::string& u) const
{
    if (u == "APPDIR")
    {
        m_unit.usesAppDir = true;
    }

    return Names::builtin(u) || Names::isRegister(u) || m_unit.vars.count(u) > 0;
}

bool LineReader::checkString(const Line& l, const Word& t, const std::string& s)
{
    std::string text;

    const auto onVar = [&](const std::string& n)
    {
        return varKnown(n);
    };

    if (Strings::validateInterpolation(s, onVar, &text))
    {
        return true;
    }

    err(l, t, text);
    return false;
}

// Every flag here has a value; what is no flag goes to `pos`.
bool LineReader::flagsWithValues(const Line& l, const Words& t, std::size_t from, std::vector<std::string>* pos,
                                 const TakeFlag& take)
{
    for (std::size_t i = from; i < t.size(); ++i)
    {
        if (t[i].startsQuoted || !t[i].text.starts_with('/'))
        {
            pos->push_back(t[i].text);
            continue;
        }

        if (i + 1 >= t.size())
        {
            err(l, t[i], T::fmt("%1 needs a value", { t[i].text }));
            return false;
        }

        const Word& flag = t[i];
        if (!take(flag, T::lower(flag.text), t[++i]))
        {
            return false;
        }
    }

    return true;
}

std::string LineReader::cleanRel(const std::string& s, bool* ok)
{
    const std::string normalizePath = Strings::normalizePath(s);

    const std::u16string wide = base::Text::toUtf16(normalizePath);
    *ok = !(normalizePath.empty() || normalizePath.starts_with('/') || (wide.size() > 1 && wide[1] == u':'));
    for (const std::string& x : base::Text::split(normalizePath, '/'))
    {
        if (x == "..")
        {
            *ok = false;
        }
    }

    return base::Fs::cleanPath(normalizePath);
}

} // namespace updraft::uds
