#include "updraft/results/Groups.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <map>

namespace updraft::results
{

using base::Text;

namespace
{

std::string machines(std::size_t n)
{
    return std::to_string(n) + (n == 1 ? " machine" : " machines");
}

// Every `what` in `s` (letters of either case) replaced by a mark, where it stands as a word of its own.
void replaceWord(std::string* s, const std::string& what)
{
    if (what.size() < 3)
    {
        return; // too short to be told from ordinary text
    }

    const auto word = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) != 0;
    };

    const std::string want = Text::lower(what);
    std::string low = Text::lower(*s), out;
    std::size_t from = 0;

    for (std::size_t at = low.find(want); at != std::string::npos; at = low.find(want, at))
    {
        const std::size_t end = at + want.size();

        if ((at > 0 && word(low[at - 1])) || (end < low.size() && word(low[end])))
        {
            ++at;
            continue;
        }

        out.append(*s, from, at - from).append("\x01");
        from = at = end;
    }

    *s = out.append(*s, from, std::string::npos);
}

void replaceAfter(std::string* s, const std::string& prefix)
{
    if (prefix.empty())
    {
        return;
    }

    std::string out;
    std::size_t from = 0;

    for (std::size_t at = s->find(prefix); at != std::string::npos; at = s->find(prefix, from))
    {
        std::size_t end = at + prefix.size();
        out.append(*s, from, end - from).append("\x01");

        while (end < s->size() && !std::isspace(static_cast<unsigned char>((*s)[end])))
        {
            ++end;
        }

        from = end;
    }

    *s = out.append(*s, from, std::string::npos);
}

// The digest of a text as it is compared: line by line, without the parts that do not count.
std::string normalised(const std::string& key, const Row& row, const TextStore& texts, const IgnoreRules& ignore)
{
    base::Sha256 hash;
    std::string line, held;
    const auto take = [&](std::string_view l)
    {
        const std::string t = ignore.apply(l, row);

        if (ignore.blanks && t.empty())
        {
            held += '\n';
            return;
        } // counts only if something follows

        hash.add(held);
        held.clear();
        hash.add(t + "\n");
    };

    texts.read(key,
               [&](std::string_view p)
               {
                   for (std::size_t from = 0;;)
                   {
                       const std::size_t end = p.find('\n', from);
                       line.append(p.substr(from, end == std::string_view::npos ? end : end - from));

                       if (end == std::string_view::npos)
                       {
                           return true;
                       }

                       take(line);
                       line.clear();
                       from = end + 1;
                   }
               });

    if (!line.empty() || !ignore.blanks)
    {
        take(line);
    }

    return hash.finish();
}

void bySize(const Report& r, std::vector<Group>* groups)
{
    std::stable_sort(groups->begin(), groups->end(),
                     [&](const Group& a, const Group& b)
                     {
                         if (a.hasText != b.hasText)
                         {
                             return a.hasText;
                         }

                         if (a.rows.size() != b.rows.size())
                         {
                             return a.rows.size() > b.rows.size();
                         }

                         return r.rows[a.rows[0]].name < r.rows[b.rows[0]].name;
                     });
}

} // namespace

std::string IgnoreRules::text() const
{
    std::vector<std::string> parts;

    if (blanks)
    {
        parts.push_back("trailing blanks");
    }

    if (names)
    {
        parts.push_back("machine names");
    }

    for (const std::string& v : values)
    {
        parts.push_back("what follows “" + v + "”");
    }

    return parts.empty() ? std::string()
                         : "Ignoring " + Text::join(parts, ", ") + ": outputs in one group can differ in that.";
}

std::vector<std::string> IgnoreRules::parse(std::string_view list)
{
    std::vector<std::string> out;

    for (std::string item : Text::split(list, ','))
    {
        item = Text::trimmed(item);

        if (!item.empty() && item.back() == '*')
        {
            item.pop_back(); // "pid *" keeps its space
        }

        if (!item.empty())
        {
            out.push_back(item);
        }
    }

    return out;
}

std::string IgnoreRules::apply(std::string_view line, const Row& row) const
{
    std::string s(line);

    if (names)
    {
        replaceWord(&s, row.name);
        replaceWord(&s, row.name.substr(0, row.name.find('.')));
        replaceWord(&s, row.machine);
    }

    for (const std::string& v : values)
    {
        replaceAfter(&s, v);
    }

    if (blanks)
    {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        {
            s.pop_back();
        }
    }

    return s;
}

// Rows with the same key are one group. The first letter keeps whole, cut and missing outputs apart: two outputs cut at
// the same place are equal only as far as anyone can see.
std::string Groups::key(const Row& row, const TextStore& texts, const IgnoreRules& ignore)
{
    if (row.text == Row::Text::None)
    {
        return "- " + row.stateText();
    }

    if (!row.hasText())
    {
        return "- " + Row::textName(row.text) + (row.text == Row::Text::Empty ? "" : " " + Row::stateName(row.state));
    }

    const std::string kind = Row::textName(row.text) + " ";

    if (!ignore.any())
    {
        return kind + row.out + "/" + row.err;
    }

    return kind + normalised(row.out, row, texts, ignore) + normalised(row.err, row, texts, ignore);
}

std::vector<Group> Groups::byOutput(const Report& r, const std::vector<std::size_t>& which, const TextStore& texts,
                                    const IgnoreRules& ignore, const Cancelled& cancelled)
{
    std::map<std::string, std::size_t> at;
    std::vector<Group> out;

    for (const std::size_t i : which)
    {
        if (cancelled && cancelled())
        {
            return {};
        }

        const Row& row = r.rows[i];
        const std::string k = key(row, texts, ignore);
        const auto [it, isNew] = at.emplace(k, out.size());

        if (isNew)
        {
            out.push_back({});
            out.back().key = k;
            out.back().whole = row.text == Row::Text::Complete || row.text == Row::Text::ServerOpened ||
                               (row.text == Row::Text::Unproven && !row.part);
            out.back().hasText = row.hasText();
        }

        out[it->second].rows.push_back(i);
    }

    for (Group& g : out)
    {
        const Row& row = r.rows[g.rows[0]];

        const std::string n = machines(g.rows.size()), note = row.textNote();
        if (row.text == Row::Text::Empty)
        {
            g.label = n + " printed nothing";
        }
        else if (!g.hasText)
        {
            g.label =
                n + ": " + (row.text == Row::Text::None ? row.stateText() : Row::stateLabel(row.state) + ". " + note);
        }
        else if (g.whole)
        {
            g.label = n + (g.rows.size() == 1 ? " printed this" : " printed the same") +
                      (row.byServer() ? ", as the fleet server says" : "");
        }
        else
        {
            g.label = n + " (not the whole output): " + note;
        }

        const auto failed = std::count_if(g.rows.begin(), g.rows.end(),
                                          [&](std::size_t i)
                                          {
                                              return r.rows[i].state == Row::State::Failed;
                                          });
        if (failed > 0 && row.text != Row::Text::None)
        {
            g.label += g.rows.size() == 1 ? ", and failed" : ", " + std::to_string(failed) + " of them failed";
        }
    }

    bySize(r, &out);
    return out;
}

std::vector<Group> Groups::byOutcome(const Report& r, const std::vector<std::size_t>& which)
{
    std::map<std::string, std::size_t> at;
    std::vector<Group> out;

    for (const std::size_t i : which)
    {
        const Row& row = r.rows[i];
        std::string label = row.stateText();

        if (row.state == Row::State::Failed && row.reason.empty() && !row.code.empty())
        {
            label += " (" + row.code + ")";
        }

        if (!row.version.empty())
        {
            label += ", on " + row.version;
        }

        const auto [it, isNew] = at.emplace(label, out.size());

        if (isNew)
        {
            out.push_back({ {}, label, label, true, false });
        }

        Group& g = out[it->second];
        g.rows.push_back(i);
        g.hasText = g.hasText || row.hasText();
    }

    for (Group& g : out)
    {
        g.label = machines(g.rows.size()) + ": " + g.label;
    }

    std::stable_sort(out.begin(), out.end(),
                     [](const Group& a, const Group& b)
                     {
                         return a.rows.size() > b.rows.size();
                     });
    return out;
}

bool Groups::outputFirst(const Report& r)
{
    const auto byOutput = [](const Push& p)
    {
        return PushKind::of(p.action).groupBy == PushKind::GroupBy::Output;
    };

    return !r.pushes.empty() && std::all_of(r.pushes.begin(), r.pushes.end(), byOutput);
}

} // namespace updraft::results
