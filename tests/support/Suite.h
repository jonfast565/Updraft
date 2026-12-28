// +--------------------------------------------------------------------------------------------------+
// | File:        Suite.h                                                                             |
// | Description: One object per suite, made on first use.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Current.h"
#include "Rows.h"
#include "Skip.h"
#include "Teardowns.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <string>

namespace updraft::test
{

// One object per suite, made on first use.
template <typename T>
class Suite
{
public:
    static T& get()
    {
        static T* instance = make();

        return *instance;
    }

    template <typename Fn>
    static void run(const char* name, Fn caseFn)
    {
        T& answer = get();

        if (skipped())
        {
            return;
        }

        Current::set(name);

        const auto body = [&](const Rows::Entry* g)
        {
            Rows::select(g, nullptr);
            runOnce(answer, caseFn);
        };

        eachGlobal(body);
    }

    template <typename DataFn, typename Fn>
    static void runData(const char* name, DataFn dataFn, Fn caseFn)
    {
        T& answer = get();

        if (skipped())
        {
            return;
        }

        Current::set(name);

        const auto body = [&](const Rows::Entry* g)
        {
            Rows::select(g, nullptr);
            Rows::local() = {};
            (answer.*dataFn)();

            if (reportSkip())
            {
                return;
            }

            for (const Rows::Entry& row : Rows::local().rows)
            {
                DOCTEST_SUBCASE(row.tag.c_str())
                {
                    Rows::select(g, &row);
                    runOnce(answer, caseFn);
                }
            }
        };

        eachGlobal(body);
    }

private:
    static T* make()
    {
        auto owned = std::make_unique<T>();
        T* raw = owned.get();

        if constexpr (requires { raw->initTestCase_data(); })
        {
            Rows::collectGlobal(true);
            raw->initTestCase_data();
            Rows::collectGlobal(false);
        }

        if constexpr (requires { raw->initTestCase(); })
        {
            raw->initTestCase();
        }

        if (Skip::take(&suiteSkip()))
        {
            suiteSkipped() = true;
        }

        auto data = [p = owned.release()]
        {
            std::unique_ptr<T> own(p);

            if constexpr (requires { p->cleanupTestCase(); })
            {
                p->cleanupTestCase();
            }
        };

        Teardowns::add(std::move(data));
        return raw;
    }

    template <typename Fn>
    static void runOnce(T& s, Fn caseFn)
    {
        struct Cleanup
        {
            T& s;

            ~Cleanup()
            {
                if constexpr (requires { s.cleanup(); })
                {
                    s.cleanup();
                }
            }
        };

        if constexpr (requires { s.init(); })
        {
            s.init();
        }

        if (reportSkip())
        {
            return;
        }

        Cleanup cleanup
        {
            s
        };

        (s.*caseFn)();
        reportSkip();
    }

    static bool reportSkip()
    {
        std::string why;

        if (!Skip::take(&why))
        {
            return false;
        }

        DOCTEST_MESSAGE("SKIP: " << why);
        return true;
    }

    static bool skipped()
    {
        if (!suiteSkipped())
        {
            return false;
        }

        DOCTEST_MESSAGE("SKIP: " << suiteSkip());
        return true;
    }

    // Global rows (initTestCase_data): every case runs once per row, as a subcase named after it.
    template <typename Body>
    static void eachGlobal(Body body)
    {
        if (Rows::global().rows.empty())
        {
            return body(nullptr);
        }

        for (const Rows::Entry& g : Rows::global().rows)
        {
            DOCTEST_SUBCASE(g.tag.c_str())
            {
                body(&g);
            }
        }
    }

    static bool& suiteSkipped()
    {
        static bool b = false;

        return b;
    }

    static std::string& suiteSkip()
    {
        static std::string text;

        return text;
    }
};

} // namespace updraft::test
