// +--------------------------------------------------------------------------------------------------+
// | File:        Pipe.h                                                                              |
// | Description: Two ends of a line, as a pair of sockets is one.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>

// Two ends of a line, as a pair of sockets is one.
struct Pipe
{
    std::mutex lock;
    std::condition_variable changed;
    std::deque<char> bytes[2];
    bool closed = false;

    void close()
    {
        const std::lock_guard guard(lock);

        closed = true;
        changed.notify_all();
    }
};
