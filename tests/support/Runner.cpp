#define DOCTEST_CONFIG_IMPLEMENT
#include "CrashTrace.h"
#include "Test.h"

#include <cstdlib>

#include <algorithm>
#include <sstream>
#include <thread>

namespace
{

// No suite, and no program a suite starts, may touch this computer's real Keychain or credential store,
// nor use the fleet server its owner signed in to or their signing key.
[[maybe_unused]] const bool kNoRealSecretStore = []
{
#ifdef _WIN32
    return _putenv_s("UPDRAFT_SECRET_STORE", "memory") == 0 &&
           _putenv_s("UPDRAFT_FLEET_PROFILE", "no-such-folder/profile.json") == 0;
#else
    return setenv("UPDRAFT_SECRET_STORE", "memory", 1) == 0 &&
           setenv("UPDRAFT_FLEET_PROFILE", "/dev/null/profile.json", 1) == 0 && unsetenv("UPDRAFT_FLEET_SERVER") == 0 &&
           unsetenv("UPDRAFT_APPROVAL_KEY") == 0;
#endif
}();

} // namespace

namespace updraft::test
{

namespace
{

struct RowState
{
    Rows::Table local, global;
    bool collectGlobal = false;
    const Rows::Entry *globalRow = nullptr, *localRow = nullptr;
};

RowState& rows()
{
    static RowState s;
    return s;
}

std::string& skipReason()
{
    static std::string s;
    return s;
}

bool& skipMarked()
{
    static bool b = false;
    return b;
}

Wait::Pump& pumpFn()
{
    static Wait::Pump p = [](std::chrono::milliseconds) {}; // no event loop: waiting only lets time pass
    return p;
}

std::vector<std::function<void()>>& teardowns()
{
    static std::vector<std::function<void()>> v;
    return v;
}

const std::any* valueIn(const Rows::Table& t, const Rows::Entry* row, std::string_view column)
{
    if (!row)
    {
        return nullptr;
    }

    const auto it = std::find(t.columns.begin(), t.columns.end(), column);

    if (it == t.columns.end())
    {
        return nullptr;
    }

    const auto i = std::size_t(it - t.columns.begin());
    return i < row->values.size() ? &row->values[i] : nullptr;
}

} // namespace

Rows::Table& Rows::local()
{
    return rows().local;
}

Rows::Table& Rows::global()
{
    return rows().global;
}

Rows::Table& Rows::current()
{
    return rows().collectGlobal ? rows().global : rows().local;
}

void Rows::collectGlobal(bool on)
{
    rows().collectGlobal = on;
}

Rows::Row Rows::newRow(std::string tag)
{
    Table& t = current();
    t.rows.push_back({ std::move(tag), {} });
    return Row(&t.rows.back().values);
}

void Rows::select(const Entry* globalRow, const Entry* localRow)
{
    rows().globalRow = globalRow;
    rows().localRow = localRow;
}

std::string Rows::currentTag()
{
    return rows().localRow ? rows().localRow->tag : std::string();
}

const std::any* Rows::find(std::string_view column)
{
    if (const std::any* v = valueIn(rows().local, rows().localRow, column))
    {
        return v;
    }

    return valueIn(rows().global, rows().globalRow, column);
}

void Skip::mark(std::string why)
{
    skipReason() = std::move(why);
    skipMarked() = true;
}

bool Skip::take(std::string* why)
{
    if (!skipMarked())
    {
        return false;
    }

    if (why)
    {
        *why = skipReason();
    }

    skipMarked() = false;
    return true;
}

namespace
{

std::string& currentName()
{
    static std::string s;
    return s;
}

} // namespace

const char* Current::function()
{
    return currentName().c_str();
}

void Current::set(std::string name)
{
    currentName() = std::move(name);
}

void Wait::setPump(Pump pump)
{
    pumpFn() = std::move(pump);
}

void Wait::pump(std::chrono::milliseconds slice)
{
    pumpFn()(slice);
}

void Wait::wait(int ms)
{
    using namespace std::chrono;

    const auto deadline = steady_clock::now() + milliseconds(ms);
    do
    {
        pump(duration_cast<milliseconds>(deadline - steady_clock::now()));
        const auto left = ceil<milliseconds>(deadline - steady_clock::now());

        if (left <= 0ms)
        {
            break;
        }

        std::this_thread::sleep_for(std::min(10ms, left));
    } while (steady_clock::now() < deadline);
}

bool Wait::until(const std::function<bool()>& done, int timeoutMs)
{
    constexpr int step = 50;

    if (!done())
    {
        wait(0);
    }

    for (int i = 0; i < timeoutMs && !done(); i += step)
    {
        wait(step);
    }

    return done();
}

bool Wait::waitFor(const std::function<bool()>& done, int timeoutMs)
{
    using namespace std::chrono;

    if (done())
    {
        return true;
    }

    const auto deadline = steady_clock::now() + milliseconds(timeoutMs);
    do
    {
        pump(0ms);

        if (done())
        {
            return true;
        }

        const auto left = ceil<milliseconds>(deadline - steady_clock::now());

        if (left <= 0ms)
        {
            break;
        }

        std::this_thread::sleep_for(std::min(10ms, left));
    } while (steady_clock::now() < deadline);

    return done();
}

bool Compare::fuzzy(double a, double b)
{
    if (a == b)
    {
        return true;
    }

    if (std::isnan(a) && std::isnan(b))
    {
        return true;
    }

    if (a == 0.0 || b == 0.0)
    {
        return std::abs(a - b) <= 1e-12; // qFuzzyIsNull's tolerance for doubles
    }

    return std::abs(a - b) * 1000000000000. <= std::min(std::abs(a), std::abs(b));
}

std::string Compare::stream(const std::function<void(std::ostream&)>& write)
{
    std::ostringstream os;
    write(os);
    return os.str();
}

void Teardowns::add(std::function<void()> f)
{
    teardowns().push_back(std::move(f));
}

void Teardowns::run()
{
    auto& v = teardowns();
    while (!v.empty())
    { // last made, first torn down
        auto f = std::move(v.back());
        v.pop_back();
        f();
    }
}

int Main::run(int argc, char** argv)
{
    CrashTrace::install();
    doctest::Context context(argc, argv);
    const int result = context.run();
    Teardowns::run();
    return result;
}

} // namespace updraft::test
