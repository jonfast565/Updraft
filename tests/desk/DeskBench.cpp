// Measures the moving test pattern from capture to decoded picture, through a real relay on this computer:
//   updraft-deskbench [tiles|h264] [seconds] [width] [height] [fps]
#include "DeskRig.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace desktest;

int main(int argc, char **argv)
{
    const bool h264 = argc > 1 && std::strcmp(argv[1], "h264") == 0;
    const int seconds = argc > 2 ? std::atoi(argv[2]) : 10;
    TestDesktop::Options o{argc > 3 ? std::atoi(argv[3]) : 1920, argc > 4 ? std::atoi(argv[4]) : 1080, 1, argc > 5 ? std::atoi(argv[5]) : 60, true};
    Rig r(o);
    r.host.codecs = {h264 ? Codec::H264 : Codec::Tiles};
    r.viewer.codecs = r.host.codecs;
    if (!r.startRelay()) return std::fprintf(stderr, "the relay did not start\n"), 1;

    std::vector<double> latency;
    std::uint32_t scaled = 0;
    std::atomic<bool> measuring{false};
    std::mutex lock;
    r.onPicture = [&](const ViewerSession::Shown &s) {
        if (!measuring) return;
        const auto now = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
        const std::lock_guard l(lock);
        latency.push_back(double(now - std::int64_t(s.captured)) / 1000);
        scaled += s.image->width() != o.width;
    };
    r.startHost();
    r.startViewer();
    if (!r.waitFor([&] { return r.pictures > 30; }, 15000)) return std::fprintf(stderr, "no pictures: %s %s\n", r.hostEnded.c_str(), r.viewerEnded.c_str()), 1;
    measuring = true;
    const auto start = Clock::now();
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    measuring = false;
    const double took = std::chrono::duration<double>(Clock::now() - start).count();
    const auto stats = r.v->stats();
    const std::lock_guard l(lock);
    if (latency.empty()) return std::fprintf(stderr, "no pictures\n"), 1;
    std::sort(latency.begin(), latency.end());
    const auto at = [&](double p) { return latency[std::min(latency.size() - 1, std::size_t(p * double(latency.size())))]; };
    std::printf("%s %dx%d@%d: %.1f fps, capture to decoded p50 %.1f ms, p95 %.1f ms, max %.1f ms, %.1f Mbit/s, round trip %.1f ms, %u of %zu pictures scaled\n",
                h264 ? "H.264" : "tiles", o.width, o.height, o.fps, double(latency.size()) / took, at(0.5), at(0.95), latency.back(), stats.megabits,
                stats.roundTripMs, scaled, latency.size());
    return 0;
}
