// Measures a session from the made-up desktop to the decoded picture, through a real relay on this computer:
//   updraft-deskbench [tiles|h264] [seconds=10] [size=1920x1080] [fps=60] [scene=pattern|still|typing|scrolling|windows] [pointer] [lighter] [mbit=N] [wait=MS]
// `pointer`: somebody moves the mouse in circles the whole time. `mbit` and `wait`: a line that carries no more, and takes that long each way.
// The latency is of pictures; what is counted both ways are the sealed messages, without the network's own headers.
#include "DeskRig.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>

using namespace desktest;

namespace
{

struct Counter
{
    std::atomic<std::uint64_t> bytes{ 0 }, messages{ 0 };
};

// The machine's or the console's end of a line of a given speed. What is sent waits here for its turn, and counts as queued.
class SlowLink final : public Link
{
public:
    SlowLink(std::unique_ptr<Link> to, Counter& counter, double bitsPerSecond, Clock::duration wait)
        : m_to(std::move(to)),
          m_counter(counter),
          m_rate(bitsPerSecond),
          m_wait(wait),
          m_thread(
              [this]
              {
                  run();
              })
    {}

    ~SlowLink() override { stop(); }

    void open(Events e) override { m_to->open(std::move(e)); }

    void send(std::string message) override
    {
        m_counter.bytes += message.size();
        ++m_counter.messages;
        const std::lock_guard lock(m_lock);
        const auto now = Clock::now();
        m_free = std::max(m_free, now) + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(
                                             m_rate > 0 ? double(message.size()) * 8 / m_rate : 0));
        m_queued += message.size();
        m_line.push_back({ m_free, m_free + m_wait, std::move(message) });
        m_wake.notify_all();
    }

    std::size_t queued() const override
    {
        const std::lock_guard lock(m_lock);
        return m_queued + m_to->queued();
    }

    void close() override
    {
        stop();
        m_to->close();
    }

private:
    struct Item
    {
        Clock::time_point left, there;
        std::string message;
    };

    void stop()
    {
        {
            const std::lock_guard lock(m_lock);
            m_over = true;
        }

        m_wake.notify_all();

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    void run()
    {
        std::unique_lock lock(m_lock);
        while (!m_over)
        {
            if (m_line.empty())
            {
                m_wake.wait(lock);
                continue;
            }

            if (const auto there = m_line.front().there; Clock::now() < there)
            {
                m_wake.wait_until(lock, there);
                continue;
            }

            std::string message = std::move(m_line.front().message);
            m_queued -= message.size();
            m_line.pop_front();
            lock.unlock();
            m_to->send(std::move(message));
            lock.lock();
        }
    }

    std::unique_ptr<Link> m_to;
    Counter& m_counter;
    double m_rate;
    Clock::duration m_wait;
    mutable std::mutex m_lock;
    std::condition_variable m_wake;
    std::deque<Item> m_line;
    std::size_t m_queued = 0;
    Clock::time_point m_free{};
    bool m_over = false;
    std::thread m_thread;
};

struct Wanted
{
    bool h264 = false, lighter = false, pointer = false;
    int seconds = 10, fps = 60, width = 1920, height = 1080;
    double mbit = 0, wait = 0;
    TestDesktop::Scene scene = TestDesktop::Scene::Pattern;
    std::string name = "pattern";

    static Wanted read(int argc, char** argv)
    {
        using S = TestDesktop::Scene;

        static const std::map<std::string, S> scenes
        {
            {
                "pattern",
                S::Pattern
            },
            {
                "still",
                S::Still
            },
            {
                "typing",
                S::Typing
            },
            {
                "scrolling",
                S::Scrolling
            },
            {
                "windows",
                S::Windows
            }
        };

        Wanted w;

        for (int i = 1; i < argc; ++i)
        {
            const std::string a = argv[i], key = a.substr(0, a.find('=')),
                              value = a.find('=') == std::string::npos ? "" : a.substr(a.find('=') + 1);
            if (a == "h264")
            {
                w.h264 = true;
            }
            else if (a == "tiles")
            {
                w.h264 = false;
            }
            else if (a == "lighter")
            {
                w.lighter = true;
            }
            else if (a == "pointer")
            {
                w.pointer = true;
            }
            else if (key == "seconds")
            {
                w.seconds = std::atoi(value.c_str());
            }
            else if (key == "fps")
            {
                w.fps = std::atoi(value.c_str());
            }
            else if (key == "mbit")
            {
                w.mbit = std::atof(value.c_str());
            }
            else if (key == "wait")
            {
                w.wait = std::atof(value.c_str());
            }
            else if (key == "size")
            {
                std::sscanf(value.c_str(), "%dx%d", &w.width, &w.height);
            }
            else if (key == "scene" && scenes.contains(value))
            {
                w.scene = scenes.at(value), w.name = value;
            }
            else
            {
                std::fprintf(stderr, "what is \"%s\"?\n", a.c_str());
                std::exit(2);
            }
        }

        return w;
    }
};

} // namespace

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

    Counter down, up; // before the rig: its links count until they are gone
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

    if (!r.waitFor(
            [&]
            {
                return r.pictures > 0;
            },
            15000))
    {
        return std::fprintf(stderr, "no pictures: %s %s\n", r.hostEnded.c_str(), r.viewerEnded.c_str()), 1;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(1500)); // the first picture is not what is measured
    const std::uint64_t down0 = down.bytes, up0 = up.bytes, messages0 = up.messages;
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
    std::sort(latency.begin(), latency.end());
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
