// +--------------------------------------------------------------------------------------------------+
// | File:        SlowLink.h                                                                          |
// | Description: The machine's or the console's end of a line of a given speed.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Counter.h"
#include "updraft/desk/Frame.h"
#include "updraft/desk/Link.h"

#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>

using namespace updraft;
using namespace updraft::desk;

// The machine's or the console's end of a line of a given speed. What is sent waits here for its turn, and counts as
// queued.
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

    void send(std::string message) override;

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
        Clock::time_point left;
        Clock::time_point there;
        std::string message;
    };

    void stop();

    void run();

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
