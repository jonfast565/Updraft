// When a Linux screen counts as unlocked: only if its desktop is one that tells logind about its lock screen.
#include "../../libs/desk/src/linux/LinuxSession.h"
#include "support/Test.h"

using namespace updraft::desk;

class TstDeskLock
{
public:
    void onlyDesktopsThatTellCount()
    {
        using S = SessionState;

        for (const char* d : { "GNOME", "ubuntu:GNOME", "KDE" })
        {
            REQUIRE_MESSAGE(LinuxSession::judge(S::Active, d) == S::Active, d);
        }

        for (const char* d : { "", "i3", "sway", "XFCE", "X-Cinnamon", "GNOMEISH", "gnome" })
        {
            REQUIRE_MESSAGE(LinuxSession::judge(S::Active, d) == S::Unknown, d);
        }

        for (const S s : { S::Locked, S::NoUser, S::Unknown })
        {
            REQUIRE(LinuxSession::judge(s, "GNOME") == s);
        }
    }

    // No loginctl here (or no session): not known, quickly the second time, and the asking thread ends with the object.
    void withoutLogindItIsNotKnown()
    {
#ifdef __APPLE__
        LinuxSession s;

        REQUIRE(s.state() == SessionState::Unknown);
        REQUIRE(s.state() == SessionState::Unknown);
#else
        UPDRAFT_SKIP("depends on this machine's session");
#endif
    }
};

UPDRAFT_CASE(TstDeskLock, onlyDesktopsThatTellCount)
UPDRAFT_CASE(TstDeskLock, withoutLogindItIsNotKnown)
