#include "Wait.h"

#include <algorithm>
#include <cstdlib>
#include <thread>

namespace updraft::test
{

Wait::Pump& Wait::pumpFn()
{
    static Wait::Pump pump = [](std::chrono::milliseconds) {}; // no event loop: waiting only lets time pass

    return pump;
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

} // namespace updraft::test
