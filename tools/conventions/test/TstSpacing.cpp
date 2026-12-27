#include "Spacing.h"

#include <doctest/doctest.h>

using conventions::Spacing;

namespace {

void becomes(const std::string &before, const std::string &after)
{
    CHECK(Spacing::added(before) == after);
    CHECK(Spacing::added(after) == after);
}

} // namespace

TEST_CASE("an empty line before a statement with braces")
{
    becomes("void f()\n{\n    int a = 1;\n    if (a) {\n    }\n    g();\n}\n",
            "void f()\n{\n    int a = 1;\n\n    if (a) {\n    }\n    g();\n}\n");
    becomes("{\n    g();\n    // why\n    // so\n    for (;;) {\n    }\n}\n", "{\n    g();\n\n    // why\n    // so\n    for (;;) {\n    }\n}\n");
    becomes("{\n    if (a) {\n    }\n    switch (b) {\n    }\n}\n", "{\n    if (a) {\n    }\n\n    switch (b) {\n    }\n}\n");
}

TEST_CASE("none at the top of a block")
{
    for (const std::string code : {"void f()\n{\n    if (a) {\n        while (b) {\n        }\n    }\n}\n",
                                   "switch (a) {\ncase 1:\n    if (b) {\n    }\n}\n",
                                   "{\n    // why\n    if (a) {\n    }\n}\n",
                                   "{\n    h([&] {\n        if (a) {\n        }\n    });\n}\n"}) {
        becomes(code, code);
    }
}

TEST_CASE("what belongs together stays together")
{
    for (const std::string code : {"{\n    if (a) {\n    } else if (b) {\n    } else {\n    }\n}\n", "{\n    do {\n    } while (a);\n}\n",
                                   "{\n    try {\n    } catch (...) {\n    }\n    return a;\n}\n"}) {
        becomes(code, code);
    }
}

TEST_CASE("an empty line before declarations that follow")
{
    becomes("{\n    if (a) {\n    }\n    const int b = 1;\n}\n", "{\n    if (a) {\n    }\n\n    const int b = 1;\n}\n");
    becomes("{\n    if (a) {\n    }\n    std::map<int, T> *b = c;\n}\n", "{\n    if (a) {\n    }\n\n    std::map<int, T> *b = c;\n}\n");
    becomes("{\n    if (a) {\n    }\n    b = c;\n}\n", "{\n    if (a) {\n    }\n    b = c;\n}\n");
}

TEST_CASE("an #if around the statement")
{
    becomes("{\n    g();\n#ifdef X\n    if (a) {\n    }\n#else\n    if (b) {\n    }\n#endif\n    if (c) {\n    }\n}\n",
            "{\n    g();\n\n#ifdef X\n    if (a) {\n    }\n#else\n    if (b) {\n    }\n#endif\n\n    if (c) {\n    }\n}\n");
}
