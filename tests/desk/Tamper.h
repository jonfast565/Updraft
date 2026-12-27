// +--------------------------------------------------------------------------------------------------+
// | File:        Tamper.h                                                                            |
// | Description: A relay that is not honest: it may change, repeat, drop or swap what one side       |
// |              sends.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Link.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using namespace updraft;
using namespace updraft::desk;

// A relay that is not honest: it may change, repeat, drop or swap what one side sends.
class Tamper final : public Link
{
public:
    using Change = std::function<std::vector<std::string>(int n, std::string m)>;

    Tamper(std::unique_ptr<Link> inner, Change c)
        : m_inner(std::move(inner)),
          m_change(std::move(c))
    {}

    void open(Events e) override { m_inner->open(std::move(e)); }

    void send(std::string m) override
    {
        for (std::string& x : m_change(m_n++, std::move(m)))
        {
            m_inner->send(std::move(x));
        }
    }

    std::size_t queued() const override { return m_inner->queued(); }

    void close() override { m_inner->close(); }

private:
    std::unique_ptr<Link> m_inner;
    Change m_change;
    int m_n = 0;
};
