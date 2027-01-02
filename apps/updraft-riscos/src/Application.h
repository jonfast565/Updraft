// +--------------------------------------------------------------------------------------------------+
// | File:        Application.h                                                                       |
// | Description: Updraft on the icon bar: it checks when it starts, every hour and when the fleet    |
// |              has something, and shows its window when somebody clicks.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MainWindow.h"
#include "RiscHost.h"
#include "updraft/legacy/Cli.h"
#include "updraft/legacy/KeeperMark.h"

#include <string>
#include <vector>

namespace updraft::riscos
{

// Updraft on the icon bar: it checks when it starts, every hour and when the fleet has something, and shows its window
// when somebody clicks.
class Application
{
public:
    using Words = std::vector<std::string>;

    // -boot: only the icon. -new: the one before put this one in its place and is about to quit.
    static constexpr const char* kNew = "-new";

    static int start(const Words& words);

private:
    Application(RiscHost& host, legacy::Cli& cli);

    static bool isOpen(); // another one is there, and was asked to show itself
    void run(bool quietly);
    void iconClicked(int button);
    void handOver() const;
    static legacy::KeeperMark mark();
    static void begin(); // the keeper beside it knows from here on that it runs
    [[noreturn]] static void giveUp();
    void show();

    static inline RiscHost* s_host = nullptr; // for giveUp()
    RiscHost& m_host;
    MainWindow m_window;
    bool m_shown = false;
    std::uint32_t m_nextBreath = 0; // in ticks: when work lets others have a turn
};

} // namespace updraft::riscos
