// +--------------------------------------------------------------------------------------------------+
// | File:        AppImageRunning.h                                                                   |
// | Description: The installed application, open for as long as this lives.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <atomic>
#include <string>
#include <thread>

// The installed application, open for as long as this lives.
class AppImageRunning
{
public:
    explicit AppImageRunning(const std::string& program);

    ~AppImageRunning()
    {
        m_stop = true;
        m_thread.join();
    }

private:
    std::atomic<bool> m_stop{ false };
    std::thread m_thread;
};
