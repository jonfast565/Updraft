#include "updraft/osv/Exposure.h"

#include <algorithm>

namespace updraft::osv
{

using Kind = Record::EventKind;

bool Exposure::concerns(const Record::Affected& a) const
{
    const std::string base = m_ecosystem.substr(0, m_ecosystem.find(':'));
    return (a.ecosystem == m_ecosystem || a.ecosystem == base) && (a.name == m_package || a.name == "*");
}

// Only versions known to have an order get here, so compare() always has an answer.
int Exposure::compare(const Bound& a, const Bound& b) const
{
    const int c = m_order(a.version, b.version).value_or(0);
    return c != 0 ? c : int(a.after) - int(b.after);
}

int Exposure::compareStarts(const std::optional<Bound>& a, const std::optional<Bound>& b) const
{
    return a && b ? compare(*a, *b) : int(a.has_value()) - int(b.has_value());
}

bool Exposure::holds(const Span& s, const std::string& v) const
{
    return (!s.from || compare(*s.from, { v }) <= 0) && (!s.to || compare({ v }, *s.to) < 0);
}

// The events in version order, each opening or closing a span: the schema's own way of reading a range.
bool Exposure::spansOf(const Record::Range& r, std::vector<Span>* out) const
{
    struct Step
    {
        std::optional<Bound> at;
        bool opens;
    };

    std::vector<Step> steps;
    std::optional<Bound> limit;
    bool limited = false, endless = false;

    for (const Record::Event& e : r.events)
    {
        if (e.kind == Kind::Introduced && e.version == "0")
        {
            steps.push_back({ std::nullopt, true });
            continue;
        }

        if (e.kind == Kind::Limit && e.version == "*")
        {
            endless = true;
            continue;
        }

        if (!known(e.version))
        {
            return false;
        }

        const Bound at
        {
            e.version,
            e.kind == Kind::LastAffected
        };

        if (e.kind != Kind::Limit)
        {
            steps.push_back({ at, e.kind == Kind::Introduced });
            continue;
        }

        if (!limited || compare(*limit, at) < 0)
        {
            limit = at; // below any one of them is enough
        }

        limited = true;
    }

    if (endless)
    {
        limit.reset();
    }

    // where one ends and another starts, the start comes last: in doubt a version is affected
    std::stable_sort(steps.begin(), steps.end(),
                     [&](const Step& a, const Step& b)
                     {
                         const int c = compareStarts(a.at, b.at);
                         return c != 0 ? c < 0 : !a.opens && b.opens;
                     });
    std::optional<Span> open;
    const auto close = [&](const std::optional<Bound>& to)
    {
        Span s
        {
            open->from,
            limit && (!to || compare(*limit, *to) < 0) ? limit : to
        };

        open.reset();

        if (!s.from || !s.to || compare(*s.from, *s.to) < 0)
        {
            out->push_back(std::move(s));
        }
    };

    for (const Step& s : steps)
    {
        if (s.opens && !open)
        {
            open = Span
            {
                s.at,
                std::nullopt
            };
        }

        if (!s.opens && open)
        {
            close(s.at);
        }
    }

    if (open)
    {
        close(std::nullopt);
    }

    return true;
}

bool Exposure::spansOf(const Record::Affected& a, std::vector<Span>* out) const
{
    std::vector<Span> mine;
    bool said = !a.versions.empty();

    for (const Record::Range& r : a.ranges)
    {
        if (r.type == "GIT")
        {
            continue; // commits; the versions it means are listed as well
        }

        said = true;

        if (!spansOf(r, &mine))
        {
            return false;
        }
    }

    const std::size_t ranges = mine.size();
    for (const std::string& v : a.versions)
    {
        if (!known(v))
        {
            return false;
        }

        const auto has = [&](const Span& s)
        {
            return holds(s, v);
        };

        if (std::none_of(mine.begin(), mine.begin() + std::ptrdiff_t(ranges), has))
        {
            mine.push_back(
            {
                Bound
                {
                v,
                false
                },
                Bound
                {
                 v,
                 true
                }
            });
        }
    }

    out->insert(out->end(), mine.begin(), mine.end());
    return said;
}

void Exposure::add(const Record& r)
{
    if (r.withdrawn)
    {
        return;
    }

    std::vector<Span> spans;
    bool concerned = false, readable = true;

    for (const Record::Affected& a : r.affected)
    {
        if (!concerns(a))
        {
            continue;
        }

        concerned = true;
        readable = spansOf(a, &spans) && readable;
    }

    if (!concerned)
    {
        return;
    }

    if (!readable)
    {
        m_unreadable.push_back(r.id);
        return;
    }

    const auto endless = [](const Span& s)
    {
        return !s.to;
    };

    const bool unfixed = std::any_of(spans.begin(), spans.end(), endless);

    if (unfixed)
    {
        m_unfixed.push_back(r.id);
    }

    if (unfixed && !m_withUnfixed)
    {
        std::erase_if(spans, endless);
    }

    if (!unfixed)
    {
        m_covered.push_back(r.id);
    }

    m_spans.insert(m_spans.end(), spans.begin(), spans.end());
}

std::vector<Exposure::Span> Exposure::affected() const
{
    std::vector<Span> sorted = m_spans, out;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [&](const Span& a, const Span& b)
                     {
                         return compareStarts(a.from, b.from) < 0;
                     });

    for (const Span& s : sorted)
    {
        const bool touches = !out.empty() && (!out.back().to || !s.from || compare(*s.from, *out.back().to) <= 0);
        if (!touches)
        {
            out.push_back(s);
            continue;
        }

        std::optional<Bound>& end = out.back().to;
        if (end && (!s.to || compare(*end, *s.to) < 0))
        {
            end = s.to;
        }
    }

    return out;
}

std::vector<Exposure::Span> Exposure::safe() const
{
    std::vector<Span> out;
    std::optional<Bound> from;

    for (const Span& s : affected())
    {
        if (s.from)
        {
            out.push_back({ from, s.from });
        }

        if (!s.to)
        {
            return out;
        }

        from = s.to;
    }

    out.push_back({ from, std::nullopt });
    return out;
}

} // namespace updraft::osv
