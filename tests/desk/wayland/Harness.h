// +--------------------------------------------------------------------------------------------------+
// | File:        Harness.h                                                                           |
// | Description: Wayland: drives a desktop backend by text commands and prints what happened, for    |
// |              trying it on a real session.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"
#include "updraft/desk/SessionStates.h"

#include <atomic>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

using namespace updraft::desk;

class Harness
{
public:
    explicit Harness(std::unique_ptr<Desktop> desk);

    ~Harness()
    {
        if (m_opening.joinable())
        {
            m_opening.join();
        }
    }

    void line(const std::string& text);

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
        const Permissions permissions = m_desk->permissions();

        say(true, m_desk->backend() + " | view: " + (permissions.view.empty() ? "yes" : permissions.view) +
                      " | control: " + (permissions.control.empty() ? "yes" : permissions.control) +
                      " | session: " + SessionStates::name(m_desk->sessionState()));
    }

    void open(std::istringstream& in); // answers at once; "opened" waits for the result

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

    void displays(std::istringstream&);

    void start(std::istringstream& in);

    void stop(std::istringstream&)
    {
        m_desk->stopCapture();
        say(true, "");
    }

    void frames(std::istringstream& in); // how many came in so many milliseconds

    void pixel(std::istringstream& in); // at 0..1: "r g b width height"

    void save(std::istringstream& in); // a PPM, to look at

    void move(std::istringstream& in)
    {
        int display = 0;
        double x = 0;
        double y = 0;
        in >> display >> x >> y;

        put(InputEvent::move(display, x, y));
    }

    void button(std::istringstream& in);

    void key(std::istringstream& in);

    void scroll(std::istringstream& in)
    {
        double right = 0;
        double down = 0;
        in >> right >> down;

        put(InputEvent::scroll(right, down));
    }

    void type(std::istringstream& in); // the rest of the line; \n and \t as written

    void release(std::istringstream&)
    {
        m_desk->releaseAll();
        say(true, "");
    }

    void ended(std::istringstream&)
    {
        const std::lock_guard guard(m_lock);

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
    std::atomic<int> m_frames{ 0 };
    std::atomic<int> m_dirty{ 0 };
    int m_ends = 0;
    std::string m_why;
    std::thread m_opening;
    bool m_ok = false;
    std::string m_result;
};
