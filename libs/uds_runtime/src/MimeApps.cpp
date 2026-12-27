#include "MimeApps.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpEnv.h"

#include <cstring>

namespace updraft::uds
{

bool MimeApps::setDefault(OpEnv& env, const std::string& op, const std::string& file, const std::string& mime,
                          const std::string& value, const std::string& onlyIfCurrent, std::string* previous,
                          OpOutcome* out)
{
    std::vector<std::string> lines = read(file);
    int group = -1;
    int at = -1;
    int end = int(lines.size());
    find(lines, mime, &group, &at, &end);
    const std::string cur = at >= 0 ? valueOf(lines[std::size_t(at)]) : std::string();

    if (previous)
    {
        *previous = cur;
    }

    if (!onlyIfCurrent.empty() && !same(cur, onlyIfCurrent))
    {
        return true;
    }

    if (same(cur, value))
    {
        return true;
    }

    edit(lines, mime, value, group, at, end);

    bool existed = false;
    if (!env.beginWrite(op, { file, mime }, file, &existed, out))
    {
        return false;
    }

    std::string err;
    if (!Files::writeFile(file, base::Text::join(lines, "\n") + "\n", 0644, &err))
    {
        *out = OpOutcome::fail(err);
        return false;
    }

    env.done();
    return true;
}

std::vector<std::string> MimeApps::read(const std::string& file)
{
    const auto text = base::Fs::readFile(file, 16 << 20);

    if (!text)
    {
        return {};
    }

    std::vector<std::string> lines = base::Text::split(base::Text::readUtf8(*text), '\n');

    if (!lines.empty() && lines.back().empty())
    {
        lines.pop_back();
    }

    return lines;
}

void MimeApps::find(const std::vector<std::string>& lines, const std::string& mime, int* group, int* at, int* end)
{
    for (int i = 0; i < int(lines.size()); ++i)
    {
        const std::string trimmed = base::Text::trimmedUnicode(lines[std::size_t(i)]);

        if (trimmed.starts_with('['))
        {
            if (*group >= 0)
            {
                *end = i;
                return;
            }

            if (trimmed == "[Default Applications]")
            {
                *group = i;
            }

            continue;
        }

        if (*group >= 0 && keyOf(trimmed) == mime)
        {
            *at = i;
        }
    }
}

void MimeApps::edit(std::vector<std::string>& lines, const std::string& mime, const std::string& value, int group,
                    int at, int end)
{
    if (value.empty())
    {
        if (at >= 0)
        {
            lines.erase(lines.begin() + at);
        }
    }
    else if (at >= 0)
    {
        lines[std::size_t(at)] = mime + "=" + value;
    }
    else if (group >= 0)
    {
        lines.insert(lines.begin() + end, mime + "=" + value);
    }
    else
    {
        if (!lines.empty())
        {
            lines.push_back({});
        }

        lines.push_back("[Default Applications]");
        lines.push_back(mime + "=" + value);
    }
}

} // namespace updraft::uds
