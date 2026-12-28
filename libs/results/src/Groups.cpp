#include "updraft/results/Groups.h"

#include "updraft/base/Text.h"
#include "updraft/results/Group.h"
#include "updraft/results/IgnoreRules.h"
#include "updraft/results/PushKind.h"

#include <algorithm>
#include <map>

namespace updraft::results
{

using base::Text;

std::string Groups::machines(std::size_t n)
{
    return std::to_string(n) + (n == 1 ? " machine" : " machines");
}

// The digest of a text as it is compared: line by line, without the parts that do not count.
std::string Groups::normalised(const std::string& key, const Row& row, const TextStore& texts,
                               const IgnoreRules& ignore)
{
    base::Sha256 hash;
    std::string line;
    std::string held;

    const auto take = [&](std::string_view l)
    {
        const std::string result = ignore.apply(l, row);

        if (ignore.blanks && result.empty())
        {
            held += '\n';
            return;
        } // counts only if something follows

        hash.add(held);
        held.clear();
        hash.add(result + "\n");
    };

    const auto out = [&](std::string_view p)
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
    };

    texts.read(key, out);

    if (!line.empty() || !ignore.blanks)
    {
        take(line);
    }

    return hash.finish();
}

void Groups::bySize(const Report& r, std::vector<Group>* groups)
{
    const auto isBefore = [&](const Group& a, const Group& b)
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
    };

    std::ranges::stable_sort(*groups, isBefore);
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
        const std::string text = key(row, texts, ignore);
        const auto [it, isNew] = at.emplace(text, out.size());

        if (isNew)
        {
            out.push_back({});
            out.back().key = text;
            out.back().whole = row.text == Row::Text::Complete || row.text == Row::Text::ServerOpened ||
                               (row.text == Row::Text::Unproven && !row.part);
            out.back().hasText = row.hasText();
        }

        out[it->second].rows.push_back(i);
    }

    for (Group& g : out)
    {
        const Row& row = r.rows[g.rows[0]];

        const std::string text = machines(g.rows.size());
        const std::string note = row.textNote();
        if (row.text == Row::Text::Empty)
        {
            g.label = text + " printed nothing";
        }
        else if (!g.hasText)
        {
            g.label = text + ": " +
                      (row.text == Row::Text::None ? row.stateText() : Row::stateLabel(row.state) + ". " + note);
        }
        else if (g.whole)
        {
            g.label = text + (g.rows.size() == 1 ? " printed this" : " printed the same") +
                      (row.byServer() ? ", as the fleet server says" : "");
        }
        else
        {
            g.label = text + " (not the whole output): " + note;
        }

        const auto matches = [&](std::size_t i)
        {
            return r.rows[i].state == Row::State::Failed;
        };

        const auto failed = std::ranges::count_if(g.rows, matches);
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

        Group& group = out[it->second];

        group.rows.push_back(i);
        group.hasText = group.hasText || row.hasText();
    }

    for (Group& g : out)
    {
        g.label = machines(g.rows.size()) + ": " + g.label;
    }

    const auto isBefore = [](const Group& a, const Group& b)
    {
        return a.rows.size() > b.rows.size();
    };

    std::ranges::stable_sort(out, isBefore);
    return out;
}

bool Groups::outputFirst(const Report& r)
{
    const auto byOutput = [](const Push& p)
    {
        return PushKind::of(p.action).groupBy == PushKind::GroupBy::Output;
    };

    return !r.pushes.empty() && std::ranges::all_of(r.pushes, byOutput);
}

} // namespace updraft::results
