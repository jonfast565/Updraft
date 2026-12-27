// +--------------------------------------------------------------------------------------------------+
// | File:        EvdevHold.h                                                                         |
// | Description: The real mice and keyboards of a Linux machine, taken from everything else while    |
// |              somebody controls it (EVIOCGRAB, so only root may): their events come here and      |
// |              nowhere else.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/LocalInput.h"

#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <thread>

namespace updraft::desk
{

// The real mice and keyboards of a Linux machine, taken from everything else while somebody controls it (EVIOCGRAB, so
// only root may): their events come here and nowhere else. The kernel gives them back when this process is gone. Never
// the ones Updraft made itself.
class EvdevHold
{
public:
    explicit EvdevHold(std::function<void()> out, std::string folder = "/dev/input");

    ~EvdevHold() { stop(); }

    EvdevHold(const EvdevHold&) = delete;
    EvdevHold& operator=(const EvdevHold&) = delete;
    LocalInput hold(bool on);
    void stop();

    enum class Kind
    {
        Neither,
        Pointer,
        Keyboard
    };
    static Kind kindOf(const std::string& name, bool escape, bool leftButton,
                       bool touch); // from what a device says of itself

private:
    struct Device
    {
        int fd = -1;
        Kind kind = Kind::Neither;
    };

    void run();
    bool grab(); // everything there is; false: a key is down, so not yet
    void drop();
    void readAll(); // waits a moment for events, and reads them
    bool read(int fd);
    static bool anyDown(int fd);
    static Kind look(int fd);
    const std::function<void()> m_out;
    const std::string m_folder;
    LocalHold m_state;
    std::map<std::string, Device> m_devices; // the thread's
    std::atomic<LocalInput> m_now{ LocalInput::Free };
    std::atomic<bool> m_on{ false };
    std::thread m_thread;
};

} // namespace updraft::desk
