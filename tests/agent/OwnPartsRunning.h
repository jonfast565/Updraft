// +--------------------------------------------------------------------------------------------------+
// | File:        OwnPartsRunning.h                                                                   |
// | Description: The part's program, open for as long as this lives.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <atomic>
#include <string>
#include <thread>

// The part's program, open for as long as this lives. As a service it is started again when it ends, and when it was
// updated.
class OwnPartsRunning
{
public:
    OwnPartsRunning(std::string program, bool service)
        : m_thread(
              [this, program = std::move(program), service]
              {
                  run(program, service);
              })
    {}

    ~OwnPartsRunning()
    {
        m_stop = true;
        m_thread.join();
    }

private:
    void run(const std::string& program, bool service);

    std::atomic<bool> m_stop{ false };
    std::thread m_thread;
};
