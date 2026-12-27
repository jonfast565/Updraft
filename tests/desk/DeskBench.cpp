// Measures a session from the made-up desktop to the decoded picture, through a real relay on this computer:
//   updraft-deskbench [tiles|h264] [seconds=10] [size=1920x1080] [fps=60]
//   [scene=pattern|still|typing|scrolling|windows] [pointer] [lighter] [mbit=N] [wait=MS]
// `pointer`: somebody moves the mouse in circles the whole time. `mbit` and `wait`: a line that carries no more, and
// takes that long each way. The latency is of pictures; what is counted both ways are the sealed messages, without the
// network's own headers.
#include "Counter.h"
#include "Rig.h"
#include "SlowLink.h"
#include "Wanted.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace desktest;

int main(int argc, char** argv)
{
    const Wanted w = Wanted::read(argc, argv);

    TestDesktop::Options o
    {
        w.width,
        w.height,
        1,
        w.fps,
        true,
        w.scene,
        w.pointer || w.scene != TestDesktop::Scene::Pattern
    };

    // before the rig: its links count until they are gone
    Counter down;
    Counter up;
    Rig r(o);
    r.host.codecs = { w.h264 ? Codec::H264 : Codec::Tiles };
    r.viewer.codecs = r.host.codecs;
    r.viewer.lighter = w.lighter;

    if (!r.startRelay())
    {
        return std::fprintf(stderr, "the relay did not start\n"), 1;
    }

    std::vector<double> latency;
    std::atomic<bool> measuring{ false };
    std::mutex lock;
    r.onPicture = [&](const ViewerSession::Shown& s)
    {
        if (!measuring)
        {
            return;
        }

        const auto now = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
        const std::lock_guard l(lock);
        latency.push_back(double(now - std::int64_t(s.captured)) / 1000);
    };

    const auto wait = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(w.wait));
    r.startHost(std::make_unique<SlowLink>(std::make_unique<RelayLink>(r.link(true)), down, w.mbit * 1e6, wait));
    r.startViewer(std::make_unique<SlowLink>(std::make_unique<RelayLink>(r.link(false)), up, w.mbit * 1e6, wait));

    const auto done = [&]
    {
        return r.pictures > 0;
    };

    if (!r.waitFor(done, 15000))
    {
        return std::fprintf(stderr, "no pictures: %s %s\n", r.hostEnded.c_str(), r.viewerEnded.c_str()), 1;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(1500)); // the first picture is not what is measured
    const std::uint64_t down0 = down.bytes;
    const std::uint64_t up0 = up.bytes;
    const std::uint64_t messages0 = up.messages;
    measuring = true;
    const auto start = Clock::now();

    for (int i = 0; Clock::now() - start < std::chrono::seconds(w.seconds); ++i)
    {
        if (w.pointer)
        {
            r.v->send(InputEvent::move(0, 0.5 + 0.3 * std::cos(i * 0.02), 0.5 + 0.3 * std::sin(i * 0.02)));
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(8)); // what an ordinary mouse reports
    }

    measuring = false;
    const double took = std::chrono::duration<double>(Clock::now() - start).count();
    const auto rate = [took](std::uint64_t bytes)
    {
        return double(bytes) * 8 / 1000 / took;
    };

    const std::lock_guard l(lock);
    std::ranges::sort(latency);
    const auto at = [&](double p)
    {
        return latency.empty() ? 0.0 : latency[std::min(latency.size() - 1, std::size_t(p * double(latency.size())))];
    };

    std::printf(
        "%-6s %-9s%s%s %5.1f fps, p50 %6.1f ms, p95 %6.1f ms | down %8.0f kbit/s | up %5.0f kbit/s in %3.0f messages/s\n",
        w.h264 ? "H.264" : "tiles", w.name.c_str(), w.pointer ? " +pointer" : "         ",
        w.lighter ? " lighter" : " as is  ", double(latency.size()) / took, at(0.5), at(0.95), rate(down.bytes - down0),
        rate(up.bytes - up0), double(up.messages - messages0) / took);
    return 0;
}
