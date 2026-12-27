#include "Spacing.h"

#include <doctest/doctest.h>

using conventions::Spacing;

namespace {

void becomes(const std::string &before, const std::string &after)
{
    CHECK(Spacing::spaced(before) == after);
    CHECK(Spacing::spaced(after) == after);
}

void stays(const std::string &code)
{
    becomes(code, code);
}

} // namespace

TEST_CASE("the example the rule was made from")
{
    const std::string after = R"(int main(int argc, char **argv)
{
    auto nothing = true;
    auto something = false;

    if (!something) {
        return 1;
    }

    for (const auto &one : something) {
        g(one);
    }

    auto blockVar = blah();
    if (blockVar) {
        h();
    }

    return 0;
}
)";
    becomes(after, after);
    std::string dense = after;

    for (std::size_t at = dense.find("\n\n"); at != std::string::npos; at = dense.find("\n\n")) {
        dense.erase(at, 1);
    }

    becomes(dense, after);
}

TEST_CASE("a variable that only the block uses stands right above it")
{
    becomes("{\n    g();\n    const int a = f();\n\n    if (a) {\n    }\n}\n", "{\n    g();\n\n    const int a = f();\n    if (a) {\n    }\n}\n");
    stays("{\n    const int a = f();\n    const auto [b, c] = h(a);\n    if (b < c) {\n    }\n}\n");
    stays("{\n    std::map<int, T> *a = f();\n    for (;;) {\n        a->g();\n    }\n}\n");
    becomes("{\n    std::string out;\n    for (;;) {\n        out += 1;\n    }\n    return out;\n}\n",
            "{\n    std::string out;\n\n    for (;;) {\n        out += 1;\n    }\n\n    return out;\n}\n");
    becomes("{\n    const std::lock_guard guard(m_lock);\n    if (b) {\n    }\n}\n",
            "{\n    const std::lock_guard guard(m_lock);\n\n    if (b) {\n    }\n}\n");
}

TEST_CASE("none at the edges of a block")
{
    stays("void f()\n{\n    if (a) {\n        while (b) {\n        }\n    }\n}\n");
    stays("switch (a) {\ncase A::b:\n    if (b) {\n    }\ncase 2:\ndefault:\n    if (c) {\n    }\n}\n");
    stays("{\n    // why\n    if (a) {\n    }\n    // nothing else\n}\n");
    stays("{\n    h([&] {\n        if (a) {\n        }\n    });\n}\n");
}

TEST_CASE("what belongs together stays together")
{
    stays("{\n    if (a) {\n    } else if (b) {\n    } else {\n    }\n}\n");
    stays("{\n    do {\n    } while (a);\n\n    try {\n    } catch (...) {\n    }\n}\n");
    becomes("{\n    g();\n    // why\n    if (a) {\n    }\n    // so\n    h();\n}\n",
            "{\n    g();\n\n    // why\n    if (a) {\n    }\n\n    // so\n    h();\n}\n");
}

TEST_CASE("an #if around the statement")
{
    becomes("{\n    g();\n#ifdef X\n    if (a) {\n    }\n#else\n    if (b) {\n    }\n#endif\n    h();\n}\n",
            "{\n    g();\n\n#ifdef X\n    if (a) {\n    }\n#else\n    if (b) {\n    }\n#endif\n\n    h();\n}\n");
}

TEST_CASE("classes and tables are left alone")
{
    stays("struct A {\n    int a = 0;\n\n    std::string b;\n    A()\n    {\n    }\n    int c;\n};\n");
    stays("class A {\npublic:\n    int a;\n    void f() const { g(); }\n    int b;\n};\n");
    stays("const T kAll[] = {\n    {1, 2},\n    {3, 4},\n};\n");
}

TEST_CASE("the other variables are a paragraph of their own, whatever the block is")
{
    for (const std::string block : {"for (const auto &one : mine) {\n    }", "if (mine) {\n    }", "while (mine) {\n    }",
                                    "switch (mine) {\n    }", "{\n        const std::lock_guard guard(mine);\n    }"}) {
        becomes("{\n    int a = 0;\n    int b = 0;\n    auto &mine = f();\n    " + block + "\n    g(a, b);\n}\n",
                "{\n    int a = 0;\n    int b = 0;\n\n    auto &mine = f();\n    " + block + "\n\n    g(a, b);\n}\n");
    }
}

TEST_CASE("a comment put right above a statement or its variable begins the paragraph")
{
    stays("{\n    int a = 0;\n\n    // why\n    if (b) {\n    }\n\n    // so\n    const int c = f();\n    if (c) {\n    }\n\n    g(a);\n}\n");
    becomes("{\n    int a = 0;\n    // why\n    const int c = f();\n    if (c) {\n    }\n    g(a);\n}\n",
            "{\n    int a = 0;\n\n    // why\n    const int c = f();\n    if (c) {\n    }\n\n    g(a);\n}\n");
}
