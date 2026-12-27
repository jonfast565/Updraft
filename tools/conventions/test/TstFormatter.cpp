#include "Formatter.h"

#include <doctest/doctest.h>

namespace {

void becomes(const std::string &before, const std::string &after)
{
    const conventions::Formatter formatter(STYLE);
    CHECK(formatter.format("a.cpp", before) == after);
    CHECK(formatter.format("a.cpp", after) == after);
}

} // namespace

TEST_CASE("no empty line at the start or end of a block")
{
    becomes("void f()\n{\n\n    if (a) {\n\n        g();\n\n    }\n\n}\n", "void f()\n{\n    if (a) {\n        g();\n    }\n}\n");
    becomes("class A {\n\npublic:\n    int a;\n\n};\n", "class A {\npublic:\n    int a;\n};\n");
}

TEST_CASE("never two empty lines in a row")
{
    becomes("void f()\n{\n    g();\n\n\n\n    h();\n}\n", "void f()\n{\n    g();\n\n    h();\n}\n");
}

TEST_CASE("the author's empty lines stay, and none are added")
{
    for (const std::string code : {"void f()\n{\n    const int a = g();\n    if (a) {\n        h();\n    }\n    i();\n}\n",
                                   "void f()\n{\n    const int a = g();\n\n    if (a) {\n        h();\n    }\n\n    i();\n}\n",
                                   "namespace n {\n\nclass A;\n\n} // namespace n\n"}) {
        becomes(code, code);
    }
}

TEST_CASE("always braces")
{
    becomes("void f()\n{\n    if (a) g(); else h();\n}\n",
            "void f()\n{\n    if (a) {\n        g();\n    } else {\n        h();\n    }\n}\n");
}
