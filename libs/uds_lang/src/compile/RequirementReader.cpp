#include "RequirementReader.h"

#include "../Patterns.h"
#include "../PayloadDisk.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>

namespace updraft::uds
{

void RequirementReader::read(const Line& l, const Words& t)
{
    if (t.size() < 2 || (t.size() < 3 && T::lower(t[1].text) != "desktop"))
    {
        err(l, "expected: Requires os|desktop|diskspace|memory|runtime|command|check ...");
        return;
    }

    RequirementIR r;
    r.kind = T::lower(t[1].text);
    r.file = l.file;
    r.line = l.line;
    std::vector<std::string> pos;

    if (!requiresFlags(l, t, &r, &pos))
    {
        return;
    }

    for (const std::string& p : pos)
    {
        if (Strings::hasVariables(p))
        {
            err(l, "Requires values must be literal");
            return;
        }
    }

    using Handler =
        bool (RequirementReader::*)(const Line&, const Words&, const std::vector<std::string>&, RequirementIR*);

    static const std::map<std::string, Handler> kinds =
    {
        {
            "os",
            &RequirementReader::requiresOs
        },
        {
            "desktop",
            &RequirementReader::requiresDesktop
        },
        {
            "diskspace",
            &RequirementReader::requiresDiskSpace
        },
        {
            "memory",
            &RequirementReader::requiresMemory
        },
        {
            "runtime",
            &RequirementReader::requiresRuntime
        },
        {
            "command",
            &RequirementReader::requiresCommand
        },
        {
            "check",
            &RequirementReader::requiresCheck
        }
    };

    const auto found = kinds.find(r.kind);

    if (found == kinds.end())
    {
        err(l, t[1],
            T::fmt("Requires: unknown kind '%1' (os, desktop, diskspace, memory, runtime, command, check)",
                   { t[1].text }));
        return;
    }

    if ((this->*found->second)(l, t, pos, &r))
    {
        m_prog.requirements.push_back(r);
    }
}

bool RequirementReader::requiresFlags(const Line& l, const Words& t, RequirementIR* r, std::vector<std::string>* pos)
{
    const auto take = [&](const Word& flag, const std::string& fl, const Word& word)
    {
        if (fl == "/dir" && r->kind == "diskspace")
        {
            r->dir = word.text;
        }
        else if (fl == "/installer" && r->kind == "runtime")
        {
            r->installer = word.text;
        }
        else if (fl == "/args" && r->kind == "runtime")
        {
            r->installerArgs = word.text;
        }
        else if (fl == "/section")
        {
            r->section = word.text;
        }
        else if (fl == "/detect" && (r->kind == "runtime" || r->kind == "command"))
        {
            r->detect = word.text;
        }
        else
        {
            err(l, flag, T::fmt("Requires %1 has no flag %2", { r->kind, flag.text }));
            return false;
        }

        if (fl != "/dir" && fl != "/args" && Strings::hasVariables(word.text))
        {
            err(l, word, T::fmt("Requires %1 must be literal", { fl }));
            return false;
        }

        return true;
    };

    return flagsWithValues(l, t, 2, pos, take);
}

bool RequirementReader::requiresOs(const Line& l, const Words&, const std::vector<std::string>& pos, RequirementIR* r)
{
    for (const std::string& p : pos)
    {
        if (!Patterns::matches("(?i)(windows|macos|linux)(>=(\\d+(\\.\\d+)*))?", p))
        {
            err(l, T::fmt("Requires os takes \"windows\", \"macos\" or \"linux\", optionally with >=VERSION (got '%1')",
                          { p }));
            return false;
        }
    }

    r->args = pos;
    return true;
}

bool RequirementReader::requiresDesktop(const Line& l, const Words&, const std::vector<std::string>& pos,
                                        RequirementIR*)
{
    if (!pos.empty())
    {
        err(l, "Requires desktop takes nothing else");
        return false;
    }

    return true;
}

bool RequirementReader::requiresDiskSpace(const Line& l, const Words&, const std::vector<std::string>& pos,
                                          RequirementIR* r)
{
    if (!requiredBytes(l, pos, r))
    {
        return false;
    }

    if (r->dir.empty())
    {
        r->dir = "$INSTDIR";
    }

    return true;
}

bool RequirementReader::requiredBytes(const Line& l, const std::vector<std::string>& pos, RequirementIR* r)
{
    if (pos.size() != 1 || !Patterns::matches("(?i)(\\d+(?:\\.\\d+)?)\\s*(B|KB|MB|GB|TB)?", pos[0]))
    {
        err(l, T::fmt("Requires %1 takes one size such as 500MB", { r->kind }));
        return false;
    }

    const std::string& one = pos[0];
    const std::size_t numberEnd = one.find_first_not_of("0123456789.");
    const std::string number = one.substr(0, numberEnd);
    const std::size_t unitAt =
        numberEnd == std::string::npos ? one.size() : one.find_first_not_of(" \t\n\v\f\r", numberEnd);
    const std::string unit = T::upper(unitAt == std::string::npos ? std::string() : one.substr(unitAt));
    const double mult = unit == "TB" ? 1e12 : unit == "GB" ? 1e9 : unit == "MB" ? 1e6 : unit == "KB" ? 1e3 : 1;
    const double bytes = std::strtod(number.c_str(), nullptr) * mult; // saturates, as the conversion did on arm64

    r->args =
    {
        T::num(bytes >= 9223372036854775808.0 ? std::numeric_limits<std::int64_t>::max()
                                              : std::int64_t(bytes))
    };
    return true;
}

bool RequirementReader::requiresRuntime(const Line& l, const Words&, const std::vector<std::string>& pos,
                                        RequirementIR* r)
{
    static const std::vector<std::string> known =
    {
        "vcredist-x64", "vcredist-x86", "vcredist-arm64", "dotnet", "dotnet-desktop", "aspnetcore"
    };

    if (pos.empty() || pos.size() > 2)
    {
        err(l, "expected: Requires runtime NAME [\"version\"] [/installer FILE] [/args \"...\"] [/detect \"cmd\"]");
        return false;
    }

    if (pos.size() == 2 && !Patterns::matches("\\d+(\\.\\d+)*", pos[1]))
    {
        err(l, T::fmt("Requires runtime: '%1' is not a version", { pos[1] }));
        return false;
    }

    if (!T::has(known, T::lower(pos[0])) && r->detect.empty())
    {
        err(l, T::fmt("Requires runtime %1: unknown runtime; give /detect \"command\" (known: %2)",
                      { pos[0], base::Text::join(known, ", ") }));
        return false;
    }

    if (!r->installer.empty() && !payloadInstaller(l, r))
    {
        return false;
    }

    r->args = { T::lower(pos[0]) };

    if (pos.size() == 2)
    {
        r->args.push_back(pos[1]);
    }

    return true;
}

bool RequirementReader::outsidePayload(const std::string& clean)
{
    if (clean.starts_with('/') || clean.starts_with(':') || clean.starts_with(".."))
    {
        return true;
    }

#ifdef _WIN32
    const std::u16string u = base::Text::toUtf16(clean);
    if (u.size() >= 2 && u[1] == u':')
    {
        return true;
    }
#endif

    return false;
}

bool RequirementReader::payloadInstaller(const Line& l, RequirementIR* r)
{
    const std::string clean = base::Fs::cleanPath(r->installer);

    if (outsidePayload(clean))
    {
        err(l, "/installer must be a file in the payload");
        return false;
    }

    if (!m_unit.payloadDir.empty() && !PayloadDisk::isFile(m_unit.payloadDir + '/' + clean))
    {
        err(l, T::fmt("/installer %1 is not in the payload", { r->installer }));
        return false;
    }

    r->installer = clean;
    return true;
}

bool RequirementReader::requiresCommand(const Line& l, const Words&, const std::vector<std::string>& pos,
                                        RequirementIR* r)
{
    if (pos.size() != 1 || !Patterns::matches("([A-Za-z0-9_.+-]+)(>=(\\d+(\\.\\d+)*))?", pos[0]))
    {
        err(l, "Requires command takes one \"name\" or \"name>=version\"");
        return false;
    }

    const std::size_t ge = pos[0].find(">=");

    r->args = { pos[0].substr(0, ge) };

    if (ge != std::string::npos && ge + 2 < pos[0].size())
    {
        r->args.push_back(pos[0].substr(ge + 2));
    }

    return true;
}

bool RequirementReader::requiresCheck(const Line& l, const Words& t, const std::vector<std::string>& pos,
                                      RequirementIR* r)
{
    if (pos.size() != 1)
    {
        err(l, "expected: Requires check Function");
        return false;
    }

    r->args = pos;
    m_unit.validators.push_back({ pos[0], "@requires", l.file, l.line, t[2].col + l.colOffset });
    return true;
}

void RequirementReader::finish()
{
    for (const RequirementIR& r : m_prog.requirements)
    {
        if (r.kind == "memory")
        {
            m_prog.minFormat = std::max(m_prog.minFormat, 4);
        }
        else if (r.kind == "desktop")
        {
            m_prog.minFormat = std::max(m_prog.minFormat, 5);
        }

        checkSection(r);
    }
}

// An older setup would take the requirement of one part for one of the whole package: format 5.
void RequirementReader::checkSection(const RequirementIR& r)
{
    if (r.section.empty())
    {
        return;
    }

    m_prog.minFormat = std::max(m_prog.minFormat, 5);

    const auto matches = [&](const SectionIR& s)
    {
        return T::ieq(s.id, r.section);
    };

    const auto found = std::find_if(m_prog.sections.begin(), m_prog.sections.end(), matches);
    if (found == m_prog.sections.end() || found->required)
    {
        m_unit.diags.push_back(m_unit.make(
            r.file, r.line, 1, Diagnostic::Severity::Error,
            T::fmt("Requires /section needs the id of a section that is not /required: '%1'", { r.section })));
    }
}

} // namespace updraft::uds
