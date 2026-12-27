// +--------------------------------------------------------------------------------------------------+
// | File:        Compare.h                                                                           |
// | Description: QCOMPARE's rules: floating point within qFuzzyCompare's tolerance, C strings by     |
// |              content, else operator==.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <ostream>
#include <string>
#include <type_traits>
#include <utility>

namespace updraft::test
{

// QCOMPARE's rules: floating point within qFuzzyCompare's tolerance, C strings by content, else operator==.
class Compare
{
public:
    struct Outcome
    {
        bool ok;
        std::string text;
    };

    template <typename T>
    static constexpr bool isInteger =
        std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, char> && !std::is_same_v<T, char8_t> &&
        !std::is_same_v<T, char16_t> && !std::is_same_v<T, char32_t> && !std::is_same_v<T, wchar_t>;

    template <typename A, typename B>
    static Outcome check(const A& a, const B& b, const char* actualText, const char* expectedText)
    {
        if (equal(a, b))
        {
            return { true, {} };
        }

        return { false, describe(actualText, a, expectedText, b) };
    }

    template <typename A, typename B>
    static bool equal(const A& a, const B& b)
    {
        if constexpr (std::is_floating_point_v<A> && std::is_floating_point_v<B>)
        {
            return fuzzy(double(a), double(b));
        }
        else if constexpr (isCString<A> && isCString<B>)
        {
            return cstring(a, b);
        }
        else if constexpr (isInteger<A> && isInteger<B>)
        {
            return std::cmp_equal(a, b); // v.size() against 3: by value
        }
        else
        {
            return a == b;
        }
    }

    template <typename A, typename B>
    static std::string describe(const char* actualText, const A& a, const char* expectedText, const B& b)
    {
        return std::string("compared values differ\n   actual (") + actualText + "): " + show(a) + "\n expected (" +
               expectedText + "): " + show(b);
    }

    template <typename T>
    static std::string show(const T& v)
    {
        if constexpr (requires(std::ostream& os) { os << v; })
        {
            const auto write = [&](std::ostream& os)
            {
                os << v;
            };

            return stream(write);
        }
        else
        {
            return "{?}";
        }
    }

private:
    template <typename T>
    static constexpr bool isCString =
        std::is_same_v<std::decay_t<T>, const char*> || std::is_same_v<std::decay_t<T>, char*>;
    static bool fuzzy(double a, double b);

    static bool cstring(const char* a, const char* b) { return a == b || (a && b && std::strcmp(a, b) == 0); }

    static std::string stream(const std::function<void(std::ostream&)>& write);
};

} // namespace updraft::test
