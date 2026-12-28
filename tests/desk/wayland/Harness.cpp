#include "Harness.h"

#include "updraft/desk/Desktop.h"
#include "updraft/fleet/Keys.h"

#include <algorithm>
#ifdef KWIN_INPUT
#include <cstdlib>
#endif
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

using namespace updraft::desk;

Harness::Harness(std::unique_ptr<Desktop> desk)
    : m_desk(std::move(desk))
{
    const auto reason = [this](const std::string& why)
    {
        const std::lock_guard guard(m_lock);

        ++m_ends;
        m_why = why;
    };

    m_desk->onEnded(reason);
}

void Harness::line(const std::string& text)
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

    const auto found = table.find(word);

    if (found == table.end())
    {
        return say(false, "unknown command");
    }

    (this->*found->second)(in);
}

void Harness::open(std::istringstream& in)
{
    std::string scope;
    in >> scope;

    if (m_opening.joinable())
    {
        m_opening.join();
    }

    m_result.clear();

    auto work = [this, scope]
    {
        std::string err;

        m_ok = m_desk->open(scope == "control" ? Scope::Control : Scope::View, &err);
        m_result = err;
    };

    m_opening = std::thread(std::move(work));
    say(true, "asking");
}

void Harness::displays(std::istringstream&)
{
    std::string out;

    for (const Display& d : m_desk->displays())
    {
        out += std::to_string(d.width) + "x" + std::to_string(d.height) + " ";
    }

    say(true, out);
}

void Harness::start(std::istringstream& in)
{
    int display = 0;
    int fps = 60;
    in >> display >> fps;
    std::string err;

    {
        const std::lock_guard guard(m_lock);

        m_last.reset();
    }

    const auto sink = [this](Frame f)
    {
        const std::lock_guard guard(m_lock);

        m_dirty += f.dirty.empty() ? 0 : 1;
        m_last = std::move(f.image);
        ++m_frames;
    };

    const bool ok = m_desk->startCapture(display, fps, sink, &err);

    say(ok, err);
}

void Harness::frames(std::istringstream& in)
{
    int ms = 1000;
    in >> ms;
    const int from = m_frames;
    const int dirty = m_dirty;
    const auto now = Clock::now();

    std::this_thread::sleep_for(std::chrono::milliseconds(ms));

    const double took = std::chrono::duration<double>(Clock::now() - now).count();
    const int n = m_frames - from;
    std::ostringstream out;

    out << n << " " << n / took << " " << m_dirty - dirty;
    say(true, out.str());
}

void Harness::pixel(std::istringstream& in)
{
    double x = 0;
    double y = 0;
    in >> x >> y;
    const std::lock_guard guard(m_lock);

    if (!m_last)
    {
        return say(false, "no picture");
    }

    const int px = std::min(int(x * m_last->width()), m_last->width() - 1);
    const int py = std::min(int(y * m_last->height()), m_last->height() - 1);
    const auto* p = m_last->pixels() + std::ptrdiff_t(py) * m_last->stride() + px * 4;
    std::ostringstream out;

    out << int(p[2]) << " " << int(p[1]) << " " << int(p[0]) << " " << m_last->width() << " " << m_last->height();
    say(true, out.str());
}

void Harness::save(std::istringstream& in)
{
    std::string file;
    in >> file;
    const std::lock_guard guard(m_lock);
    std::FILE* otherFile = m_last ? std::fopen(file.c_str(), "wb") : nullptr;

    if (!otherFile)
    {
        return say(false, "no picture");
    }

    std::fprintf(otherFile, "P6 %d %d 255\n", m_last->width(), m_last->height());

    for (int y = 0; y < m_last->height(); ++y)
    {
        for (int x = 0; x < m_last->width(); ++x)
        {
            const auto* p = m_last->pixels() + std::ptrdiff_t(y) * m_last->stride() + x * 4;
            const unsigned char rgb[] = { p[2], p[1], p[0] };

            std::fwrite(rgb, 1, 3, otherFile);
        }
    }

    std::fclose(otherFile);
    say(true, file);
}

void Harness::button(std::istringstream& in)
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

void Harness::key(std::istringstream& in)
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

void Harness::type(std::istringstream& in)
{
    std::string text;
    std::string out;

    std::getline(in >> std::ws, text);

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const bool escape = text[i] == '\\' && i + 1 < text.size() && (text[i + 1] == 'n' || text[i + 1] == 't');

        out += escape ? (text[++i] == 'n' ? '\n' : '\t') : text[i];
    }

    put(InputEvent::type(out));
}
