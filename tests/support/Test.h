#pragma once
// The std test harness: doctest, plus what the suites used from QtTest. A suite is a class whose public member
// functions are its cases (UPDRAFT_CASE / UPDRAFT_DATA_CASE register them in declaration order); like QtTest, one object
// serves the whole suite, initTestCase() runs before its first case and cleanupTestCase() at exit, init() and cleanup()
// around every case (cleanup() also after a failure), and a `<case>_data()` function adds rows, each run as a subcase.
#include <doctest/doctest.h>

#include <any>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace updraft::test
{

// Rows of a data-driven case: `_data()` declares columns and adds rows, the case reads its row's values by name.
class Rows
{
public:
    class Row
    {
    public:
        template <typename T>
        Row& operator<<(T&& value)
        {
            m_values->push_back(std::any(std::decay_t<T>(std::forward<T>(value))));
            return *this;
        }

        explicit Row(std::vector<std::any>* values)
            : m_values(values)
        {}

    private:
        std::vector<std::any>* m_values;
    };

    struct Entry
    {
        std::string tag;
        std::vector<std::any> values;
    };

    struct Table
    {
        std::vector<std::string> columns;
        std::vector<Entry> rows;
    };

    static void column(std::string name) { current().columns.push_back(std::move(name)); }

    static Row newRow(std::string tag);

    template <typename T>
    static T fetch(std::string_view column)
    {
        const std::any* v = find(column);
        REQUIRE_MESSAGE(v, "no data column '" << std::string(column) << "'");
        const T* t = std::any_cast<T>(v);
        REQUIRE_MESSAGE(t, "data column '" << std::string(column) << "' does not hold this type");
        return *t;
    }

    static Table& local();
    static Table& global();
    static void collectGlobal(bool on); // while initTestCase_data() runs, rows go to the global table
    static void select(const Entry* globalRow, const Entry* localRow);
    static std::string currentTag();

private:
    static Table& current();
    static const std::any* find(std::string_view column);
};

// QSKIP: the case (or, from initTestCase, the suite) stops and is reported as skipped, not failed.
class Skip
{
public:
    static void mark(std::string why);
    static bool take(std::string* why = nullptr); // and clear it
};

// The running case's name (QTest::currentTestFunction).
class Current
{
public:
    static const char* function();
    static void set(std::string name);
};

// Waiting while the event loop the suite runs on does its work, with QtTest's timing: wait() is QTest::qWait (process
// events, then sleep up to 10 ms, until the time is up), until() is the QTRY_* loop (check, process once, then 50 ms
// steps), waitFor() is QTest::qWaitFor (check after every round of events). The main installs the pump that
// processes one round of events for at most the given time (QtPump for a Qt event loop).
class Wait
{
public:
    using Pump = std::function<void(std::chrono::milliseconds maxTime)>;
    static void setPump(Pump pump);
    static void pump(std::chrono::milliseconds maxTime);
    static void wait(int ms);
    static bool until(const std::function<bool()>& done, int timeoutMs = 5000);
    static bool waitFor(const std::function<bool()>& done, int timeoutMs = 5000);
};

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
            return stream(
                [&](std::ostream& os)
                {
                    os << v;
                });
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

// Run at exit by the test main: suites tear down (cleanupTestCase, then the destructor) after every case ran.
class Teardowns
{
public:
    static void add(std::function<void()> f);
    static void run();
};

// The entry point the mains share; a suite with its own main() (to set TZ first, say) calls it.
class Main
{
public:
    static int run(int argc, char** argv);
};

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
        T& s = get();

        if (skipped())
        {
            return;
        }

        Current::set(name);
        eachGlobal(
            [&](const Rows::Entry* g)
            {
                Rows::select(g, nullptr);
                runOnce(s, caseFn);
            });
    }

    template <typename DataFn, typename Fn>
    static void runData(const char* name, DataFn dataFn, Fn caseFn)
    {
        T& s = get();

        if (skipped())
        {
            return;
        }

        Current::set(name);
        eachGlobal(
            [&](const Rows::Entry* g)
            {
                Rows::select(g, nullptr);
                Rows::local() = {};
                (s.*dataFn)();

                if (reportSkip())
                {
                    return;
                }

                for (const Rows::Entry& row : Rows::local().rows)
                {
                    DOCTEST_SUBCASE(row.tag.c_str())
                    {
                        Rows::select(g, &row);
                        runOnce(s, caseFn);
                    }
                }
            });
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

        Teardowns::add(
            [p = owned.release()]
            {
                std::unique_ptr<T> own(p);

                if constexpr (requires { p->cleanupTestCase(); })
                {
                    p->cleanupTestCase();
                }
            });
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

        Cleanup c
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
        static std::string s;
        return s;
    }
};

} // namespace updraft::test

// QtTest's assertions. Like QVERIFY and QCOMPARE they end the case on failure.
// One full expression, as in QCOMPARE: values that refer into temporaries are compared before the temporaries die.
#define UPDRAFT_COMPARE(actual, expected)                                                                             \
    do {                                                                                                               \
        const ::updraft::test::Compare::Outcome updraft_outcome_ =                                                     \
            ::updraft::test::Compare::check((actual), (expected), #actual, #expected);                                 \
        DOCTEST_REQUIRE_MESSAGE(updraft_outcome_.ok, updraft_outcome_.text);                                          \
    } while (0)
#define UPDRAFT_SKIP(why)                                                                                              \
    do {                                                                                                               \
        ::updraft::test::Skip::mark(why);                                                                              \
        return;                                                                                                        \
    } while (0)
#define UPDRAFT_TRY(cond, ms) DOCTEST_REQUIRE_MESSAGE(::updraft::test::Wait::waitFor([&] { return bool(cond); }, (ms)), #cond)
#define UPDRAFT_TRY_MESSAGE(cond, message, ms) \
    DOCTEST_REQUIRE_MESSAGE(::updraft::test::Wait::waitFor([&] { return bool(cond); }, (ms)), message)
#define UPDRAFT_TRY_COMPARE(actual, expected, ms)                                                                      \
    do {                                                                                                               \
        ::updraft::test::Wait::waitFor([&] { return ::updraft::test::Compare::equal((actual), (expected)); }, (ms));     \
        UPDRAFT_COMPARE(actual, expected);                                                                             \
    } while (0)
#define UPDRAFT_FETCH(Type, name) Type name = ::updraft::test::Rows::fetch<Type>(#name)

// Registration, in the order the suite declares its cases.
#define UPDRAFT_CASE(Cls, fn) \
    DOCTEST_TEST_CASE(#Cls "::" #fn) { ::updraft::test::Suite<Cls>::run(#fn, &Cls::fn); }
#define UPDRAFT_DATA_CASE(Cls, fn) \
    DOCTEST_TEST_CASE(#Cls "::" #fn) { ::updraft::test::Suite<Cls>::runData(#fn, &Cls::fn##_data, &Cls::fn); }
