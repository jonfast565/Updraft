// +--------------------------------------------------------------------------------------------------+
// | File:        Exposure.h                                                                          |
// | Description: Which versions of one package are affected by any of the records added.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/osv/Export.h"
#include "updraft/osv/Record.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::osv
{

// Which versions of one package are affected by any of the records added.
class UPDRAFT_OSV_EXPORT Exposure
{
public:
    using Order = std::function<std::optional<int>(const std::string&, const std::string&)>; // nullopt: not a version

    // A place between versions: just before `version`, or just after it.
    struct Bound
    {
        std::string version;
        bool after = false;
    };

    // From `from` (none: the first version ever) up to `to` (none: every later version, so nothing fixes it yet).
    struct Span
    {
        std::optional<Bound> from;
        std::optional<Bound> to;
    };

    // `ecosystem` as records write it, "Debian:13"; a record for all of "Debian" counts too.
    Exposure(std::string ecosystem, std::string package, Order order, bool withUnfixed)
        : m_ecosystem(std::move(ecosystem)),
          m_package(std::move(package)),
          m_order(std::move(order)),
          m_withUnfixed(withUnfixed)
    {}

    void add(const Record& r);

    std::vector<Span> affected() const; // merged, in order
    std::vector<Span> safe() const;     // the rest

    const std::vector<std::string>& covered() const { return m_covered; } // records whose fixes the spans hold

    const std::vector<std::string>& unfixed() const { return m_unfixed; } // every later version is affected

    const std::vector<std::string>& unreadable() const
    {
        return m_unreadable;
    } // versions without an order, or only commits

    bool named() const { return !m_covered.empty() || !m_unfixed.empty() || !m_unreadable.empty(); }

private:
    // One event of a range: from `at` on (none: from the first version ever) versions are affected, or not any more.
    struct Step
    {
        std::optional<Bound> at;
        bool opens;
    };

    bool concerns(const Record::Affected& a) const;
    bool spansOf(const Record::Affected& a, std::vector<Span>* out) const;
    bool spansOf(const Record::Range& r, std::vector<Span>* out) const;
    bool stepsOf(const Record::Range& r, std::vector<Step>* steps, std::optional<Bound>* limit) const;
    // Cut off at the limit, and left out when nothing is in it.
    void addSpan(const std::optional<Bound>& from, const std::optional<Bound>& to, const std::optional<Bound>& limit,
                 std::vector<Span>* out) const;

    bool known(const std::string& v) const { return m_order(v, v).has_value(); }

    int compare(const Bound& a, const Bound& b) const;
    int compareStarts(const std::optional<Bound>& a, const std::optional<Bound>& b) const;
    bool holds(const Span& s, const std::string& version) const;

    std::string m_ecosystem;
    std::string m_package;
    Order m_order;
    bool m_withUnfixed;
    std::vector<Span> m_spans;
    std::vector<std::string> m_covered;
    std::vector<std::string> m_unfixed;
    std::vector<std::string> m_unreadable;
};

} // namespace updraft::osv
