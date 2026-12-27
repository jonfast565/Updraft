#include "Condition.h"
#include "Formatter.h"
#include "Guards.h"

#include <doctest/doctest.h>

using conventions::Condition;
using conventions::Guards;

namespace {

std::string laidOut(const std::string &code)
{
    return conventions::Formatter(STYLE).format("a.cpp", code);
}

void becomes(const std::string &before, const std::string &after)
{
    CHECK(laidOut(Guards::first(before)) == laidOut(after));
    CHECK(Guards::first(after) == after);
}

void stays(const std::string &code)
{
    CHECK(Guards::first(code) == code);
}

std::string opposite(const std::string &condition)
{
    return Condition(condition).opposite();
}

} // namespace

TEST_CASE("the opposite of a condition")
{
    CHECK(opposite("a") == "!a");
    CHECK(opposite("!a.b()->c[1]") == "a.b()->c[1]");
    CHECK(opposite("a == b + 1") == "a != b + 1");
    CHECK(opposite("a && !b && c() != 2") == "!a || b || c() == 2");
    CHECK(opposite("!a || b") == "a && !b");
    CHECK(opposite("!(a && b)") == "(a && b)");
    CHECK(opposite("(a || b) && c") == "!(a || b) || !c");
}

TEST_CASE("no opposite where it could mean something else or be hard to read")
{
    for (const std::string one : {"a < b", "a && b > 0", "a && b || c", "a & b", "auto a = b()", "a ? b : c", "-a", "a, b", "a == b == c"}) {
        CHECK(opposite(one).empty());
    }
}

TEST_CASE("an if about the rest of a function becomes an early return")
{
    becomes("void f()\n{\n    a();\n    if (b && !c) {\n        for (;;) {\n            d();\n        }\n    }\n}\n",
            "void f()\n{\n    a();\n    if (!b || c) {\n        return;\n    }\n    for (;;) {\n        d();\n    }\n}\n");
    becomes("auto g = [&](int a) {\n    if (a) {\n        if (b == 1) {\n            while (c) {\n            }\n        }\n    }\n};\n",
            "auto g = [&](int a) {\n    if (!a) {\n        return;\n    }\n    if (b != 1) {\n        return;\n    }\n    while (c) {\n    }\n};\n");
}

TEST_CASE("in a loop it goes on with the next one, and the comment stays with what is done")
{
    becomes("int f()\n{\n    for (int i : all) {\n        // why\n        if (i) {\n            const int b = i;\n            if (b == 1) {\n                c();\n            }\n        }\n    }\n    return 1;\n}\n",
            "int f()\n{\n    for (int i : all) {\n        if (!i) {\n            continue;\n        }\n        // why\n        const int b = i;\n        if (b == 1) {\n            c();\n        }\n    }\n    return 1;\n}\n");
}

TEST_CASE("no else after a return")
{
    becomes("int f()\n{\n    if (a) {\n        return 1;\n    } else if (b) {\n        return 2;\n    } else {\n        const int c = d();\n        return c;\n    }\n}\n",
            "int f()\n{\n    if (a) {\n        return 1;\n    }\n    if (b) {\n        return 2;\n    }\n    const int c = d();\n    return c;\n}\n");
}

TEST_CASE("these stay")
{
    const std::string deep = "        for (;;) {\n            d();\n        }\n";
    stays("void f()\n{\n    if (a) {\n        b();\n    }\n}\n");                                           // short
    stays("void f()\n{\n    if (a) {\n" + deep + "    }\n    g();\n}\n");                                    // something comes after it
    stays("void f()\n{\n    if (a) {\n" + deep + "    } else {\n        g();\n    }\n}\n");
    stays("void f(int b)\n{\n    if (a) {\n        int b = 1;\n" + deep + "    }\n}\n");                     // the name is taken
    stays("void f()\n{\n    if (const auto a = g()) {\n" + deep + "    }\n}\n");
    stays("void f()\n{\n    if constexpr (a) {\n" + deep + "    }\n}\n");
    stays("int main()\n{\n    if (a) {\n" + deep + "    }\n}\n");
    stays("Task f()\n{\n    if (a) {\n        co_await b();\n" + deep + "    }\n}\n");
    stays("void f()\n{\n    SUBCASE(\"a\") {\n        if (a) {\n" + deep + "        }\n    }\n    g();\n}\n");
    stays("void f()\n{\n    if (a) {\n" + deep + "#ifdef X\n        g();\n#endif\n    }\n}\n");
    stays("int f()\n{\n    if (a) {\n        return 1;\n    } else {\n        const Lock lock(b);\n        c();\n    }\n    d();\n    return 2;\n}\n");
    stays("int f()\n{\n    if (const int a = g()) {\n        return a;\n    } else {\n        return a + 1;\n    }\n}\n");
    stays("int f()\n{\n    if constexpr (a) {\n        return 1;\n    } else {\n        return 2;\n    }\n}\n");
}
