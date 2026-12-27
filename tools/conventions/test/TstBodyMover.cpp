#include "BodyMover.h"

#include <doctest/doctest.h>

using conventions::BodyMover;

namespace {

const std::string kLong = "{\n        a();\n        b();\n        c();\n        d();\n        e();\n        f();\n    }";

void moves(const std::string &head, const std::string &declared, const std::string &defined)
{
    const std::string text = "class A : public B {\npublic:\n    " + head + kLong + "\n    int m_a = 0;\n};";
    const BodyMover mover(text, "A", {"Inner"});
    CHECK(mover.header() == "class A : public B {\npublic:\n    " + declared + "\n    int m_a = 0;\n};");
    REQUIRE(mover.bodies().size() == 1);
    CHECK(mover.bodies()[0] == defined + kLong);
}

void stays(const std::string &member)
{
    const std::string text = "class A {\n    " + member + "\n};";
    const BodyMover mover(text, "A", {"Inner"});
    CHECK(mover.header() == text);
    CHECK(mover.bodies().empty());
}

} // namespace

TEST_CASE("a longer body goes, the declaration stays")
{
    moves("void run(int a, const T &b = {1, 2}, int c = f(3, 4)) const\n    ", "void run(int a, const T &b = {1, 2}, int c = f(3, 4)) const;",
          "void A::run(int a, const T &b, int c) const\n");
    moves("static std::map<int, T> all()\n    ", "static std::map<int, T> all();", "std::map < int , T > A::all()\n");
    moves("[[nodiscard]] virtual bool is(int a) const noexcept override\n    ",
          "[[nodiscard]] virtual bool is(int a) const noexcept override;", "bool A::is(int a) const noexcept\n");
    moves("void again() // the agent stops and starts\n    ", "void again(); // the agent stops and starts", "void A::again()\n");
}

TEST_CASE("constructors, destructors and operators")
{
    moves("explicit A(int a) : B(a), m_a{a}, m_b(1)\n    ", "explicit A(int a);", "A::A(int a)\n: B(a), m_a{a}, m_b(1)\n    ");
    moves("~A() override\n    ", "~A() override;", "A::~A()\n");
    moves("bool operator()(int a) const\n    ", "bool operator()(int a) const;", "bool A::operator()(int a) const\n");
    moves("explicit operator bool() const\n    ", "explicit operator bool() const;", "A::operator bool() const\n");
    moves("A &operator=(const A &a)\n    ", "A &operator=(const A &a);", "A & A::operator=(const A &a)\n");
}

TEST_CASE("what it gives back can be a type of its own")
{
    moves("Inner find()\n    ", "Inner find();", "A::Inner A::find()\n");
    moves("std::vector<Inner> all()\n    ", "std::vector<Inner> all();", "std::vector < A::Inner > A::all()\n");
    moves("Other::Inner find()\n    ", "Other::Inner find();", "Other::Inner A::find()\n");
}

TEST_CASE("these stay")
{
    stays("void a()\n    {\n        b();\n    }");
    stays("template <class T> void a()\n    " + kLong);
    stays("friend bool operator==(const A &a, const A &b)\n    " + kLong);
    stays("static constexpr int a()\n    " + kLong);
    stays("auto a()\n    " + kLong);
    stays("std::function<void()> a = [this]\n    " + kLong + ";");
    stays("struct Inner {\n        void a()\n    " + kLong + "\n    };");
    stays("#ifdef X\n    void a()\n    " + kLong + "\n#endif");
    stays("Q_OBJECT\n    Q_PROPERTY(int a READ a)\npublic:\n    int a() const;");
}
