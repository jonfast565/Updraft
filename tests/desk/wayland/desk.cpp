// The Wayland backend, driven line by line from stdin by check.py: each line is a command, each answer one line of
// "ok ..." or "no <reason>". For the test containers only (README.md); nothing here answers a portal's dialog.
#include "updraft/desk/Desktop.h"

#ifdef KWIN_INPUT
#include "KwinInput.h"
#endif

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

using namespace updraft::desk;

namespace
{

class Harness
{
public:
    explicit Harness(std::unique_ptr<Desktop> desk)
        : m_desk(std::move(desk))
    {
        m_desk->onEnded(
            [this](const std::string& why)
            {
                const std::lock_guard l(m_lock);
                ++m_ends;
                m_why = why;
            });
    }

    ~Harness()
    {
        if (m_opening.joinable())
        {
            m_opening.join();
        }
    }

    void line(const std::string& text)
    {
        std::istringstream in(text);
        std::string word;
        in >> word;

        static const std::map<std::string, void (Harness::*)(std::istringstream&)> table =
        {
            {
                "facts",
                &Harness::facts
            },
            {
                "open",
                &Harness::open
            },
            {
                "opened",
                &Harness::opened
            },
            {
                "interrupt",
                &Harness::interrupt
            },
            {
                "displays",
                &Harness::displays
            },
            {
                "start",
                &Harness::start
            },
            {
                "stop",
                &Harness::stop
            },
            {
                "frames",
                &Harness::frames
            },
            {
                "pixel",
                &Harness::pixel
            },
            {
                "save",
                &Harness::save
            },
            {
                "move",
                &Harness::move
            },
            {
                "button",
                &Harness::button
            },
            {
                "key",
                &Harness::key
            },
            {
                "scroll",
                &Harness::scroll
            },
            {
                "type",
                &Harness::type
            },
            {
                "release",
                &Harness::release
            },
            {
                "ended",
                &Harness::ended
            },
            {
                "close",
                &Harness::close
            }
        };

        const auto f = table.find(word);

        if (f == table.end())
        {
            return say(false, "unknown command");
        }

        (this->*f->second)(in);
    }

private:
    static void say(bool ok, const std::string& text) { std::cout << (ok ? "ok " : "no ") << text << std::endl; }

    void put(const InputEvent& e)
    {
        std::string err;
        const bool ok = m_desk->inject(e, &err);
        say(ok, err);
    }

    void facts(std::istringstream&)
    {
        const Permissions p = m_desk->permissions();
        say(true, m_desk->backend() + " | view: " + (p.view.empty() ? "yes" : p.view) +
                      " | control: " + (p.control.empty() ? "yes" : p.control) +
                      " | session: " + SessionStates::name(m_desk->sessionState()));
    }

    void open(std::istringstream& in) // answers at once; "opened" waits for the result
    {
        std::string scope;
        in >> scope;

        if (m_opening.joinable())
        {
            m_opening.join();
        }

        m_result.clear();
        m_opening = std::thread(
            [this, scope]
            {
                std::string err;
                m_ok = m_desk->open(scope == "control" ? Scope::Control : Scope::View, &err);
                m_result = err;
            });
        say(true, "asking");
    }

    void opened(std::istringstream&)
    {
        if (m_opening.joinable())
        {
            m_opening.join();
        }

        say(m_ok, m_result);
    }

    void interrupt(std::istringstream&)
    {
        m_desk->interrupt();
        say(true, "");
    }

    void displays(std::istringstream&)
    {
        std::string out;

        for (const Display& d : m_desk->displays())
        {
            out += std::to_string(d.width) + "x" + std::to_string(d.height) + " ";
        }

        say(true, out);
    }

    void start(std::istringstream& in)
    {
        int display = 0, fps = 60;
        in >> display >> fps;
        std::string err;

        {
            const std::lock_guard l(m_lock);
            m_last.reset();
        }

        const bool ok = m_desk->startCapture(
            display, fps,
            [this](Frame f)
            {
                const std::lock_guard l(m_lock);
                m_dirty += f.dirty.empty() ? 0 : 1;
                m_last = std::move(f.image);
                ++m_frames;
            },
            &err);
        say(ok, err);
    }

    void stop(std::istringstream&)
    {
        m_desk->stopCapture();
        say(true, "");
    }

    void frames(std::istringstream& in) // how many came in so many milliseconds
    {
        int ms = 1000;
        in >> ms;
        const int from = m_frames, dirty = m_dirty;
        const auto t = Clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        const double took = std::chrono::duration<double>(Clock::now() - t).count();
        const int n = m_frames - from;
        std::ostringstream o;
        o << n << " " << n / took << " " << m_dirty - dirty;
        say(true, o.str());
    }

    void pixel(std::istringstream& in) // at 0..1: "r g b width height"
    {
        double x = 0, y = 0;
        in >> x >> y;
        const std::lock_guard l(m_lock);

        if (!m_last)
        {
            return say(false, "no picture");
        }

        const int px = std::min(int(x * m_last->width()), m_last->width() - 1),
                  py = std::min(int(y * m_last->height()), m_last->height() - 1);
        const auto* p = m_last->pixels() + std::ptrdiff_t(py) * m_last->stride() + px * 4;
        std::ostringstream o;
        o << int(p[2]) << " " << int(p[1]) << " " << int(p[0]) << " " << m_last->width() << " " << m_last->height();
        say(true, o.str());
    }

    void save(std::istringstream& in) // a PPM, to look at
    {
        std::string file;
        in >> file;
        const std::lock_guard l(m_lock);
        std::FILE* f = m_last ? std::fopen(file.c_str(), "wb") : nullptr;

        if (!f)
        {
            return say(false, "no picture");
        }

        std::fprintf(f, "P6 %d %d 255\n", m_last->width(), m_last->height());

        for (int y = 0; y < m_last->height(); ++y)
        {
            for (int x = 0; x < m_last->width(); ++x)
            {
                const auto* p = m_last->pixels() + std::ptrdiff_t(y) * m_last->stride() + x * 4;
                const unsigned char rgb[] = { p[2], p[1], p[0] };
                std::fwrite(rgb, 1, 3, f);
            }
        }

        std::fclose(f);
        say(true, file);
    }

    void move(std::istringstream& in)
    {
        int display = 0;
        double x = 0, y = 0;
        in >> display >> x >> y;
        put(InputEvent::move(display, x, y));
    }

    void button(std::istringstream& in)
    {
        std::string name;
        int down = 0;
        in >> name >> down;

        static const std::map<std::string, MouseButton> names =
        {
            {
                "left",
                MouseButton::Left
            },
            {
                "right",
                MouseButton::Right
            },
            {
                "middle",
                MouseButton::Middle
            }
        };

        put(InputEvent::press(names.at(name), down != 0));
    }

    void key(std::istringstream& in)
    {
        std::string name;
        int down = 0;
        in >> name >> down;
        const auto usage = updraft::fleet::Keys::usage(name);

        if (!usage)
        {
            return say(false, "no such key");
        }

        put(InputEvent::key(*usage, down != 0));
    }

    void scroll(std::istringstream& in)
    {
        double right = 0, down = 0;
        in >> right >> down;
        put(InputEvent::scroll(right, down));
    }

    void type(std::istringstream& in) // the rest of the line; \n and \t as written
    {
        std::string text, out;
        std::getline(in >> std::ws, text);

        for (std::size_t i = 0; i < text.size(); ++i)
        {
            const bool escape = text[i] == '\\' && i + 1 < text.size() && (text[i + 1] == 'n' || text[i + 1] == 't');
            out += escape ? (text[++i] == 'n' ? '\n' : '\t') : text[i];
        }

        put(InputEvent::type(out));
    }

    void release(std::istringstream&)
    {
        m_desk->releaseAll();
        say(true, "");
    }

    void ended(std::istringstream&)
    {
        const std::lock_guard l(m_lock);
        say(true, std::to_string(m_ends) + " " + m_why);
        m_ends = 0;
        m_why.clear();
    }

    void close(std::istringstream&)
    {
        m_desk->close();
        say(true, "");
    }

    std::unique_ptr<Desktop> m_desk;
    std::mutex m_lock;
    ImagePtr m_last;
    std::atomic<int> m_frames{ 0 }, m_dirty{ 0 };
    int m_ends = 0;
    std::string m_why;
    std::thread m_opening;
    bool m_ok = false;
    std::string m_result;
};

} // namespace

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
#ifdef KWIN_INPUT
    Harness h(std::make_unique<KwinInput>());
#else
    // --unattended: the kernel's own picture and input, as root (tests/desk/unattended)
    const std::string first = argc > 1 ? argv[1] : "/tmp/desk-state";
    Harness h(first == "--unattended" ? Backends::unattended() : Backends::make(first));
#endif

    for (std::string text; std::getline(std::cin, text);)
    {
        h.line(text);
    }
}
