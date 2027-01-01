#include "updraft/fleet/DeskEnding.h"

namespace updraft::fleet
{

DeskEnding DeskEnding::of(const std::string& reason)
{
    static constexpr struct
    {
        const char* reason;
        const char* outcome;
        const char* words;
    } kEndings[] =
    {
        { "done", "applied", "it finished" },
        { "ended-here", "applied", "someone at this machine ended it" },
        { "ended-by-viewer", "applied", "the viewer ended it" },
        { "expired", "applied", "its time was up" },
        { "locked", "applied", "the screen was locked" },
        { "interrupted", "applied", "someone used the mouse or keyboard" },
        { "disconnected", "failed", "the connection was lost" },
        { "timeout", "failed", "the viewer stopped answering" },
        { "no-viewer", "failed", "the viewer never joined" },
        { "tampered", "failed", "the connection was tampered with" },
        { "protocol", "failed", "the viewer sent something invalid" },
        { "no-permission", "refused", "the system did not allow it" },
        { "declined", "refused", "someone said no when the desktop asked" },
        { "no-interaction", "refused", "the desktop was not allowed to be controlled when it asked" },
        { "unsupported", "refused", "this desktop does not support it" },
        { "portal-closed", "applied", "the desktop ended the sharing" },
        { "session-moved", "failed", "another person's session came to the screen" },
        { "input", "failed", "the system refused the input" },
        { "capture", "failed", "the screen could not be captured" },
    };

    for (const auto& e : kEndings)
    {
        if (reason == e.reason)
        {
            return { e.reason, e.outcome, e.words };
        }
    }

    return { "failed", "failed", "something went wrong" };
}

std::string DeskEnding::Counts::text() const
{
    std::string out;

    if (seconds > 0)
    {
        out += ", " + plural(seconds, "second");
    }

    if (controlled > 0)
    {
        out += ", controlled for " + plural(controlled, "second");
    }

    if (heard > 0)
    {
        out += ", heard its sound for " + plural(heard, "second");
    }

    if (listened > 0)
    {
        out += ", listened to its microphone for " + plural(listened, "second");
    }

    if (spoke > 0)
    {
        out += ", spoke for " + plural(spoke, "second");
    }

    if (characters > 0)
    {
        out += ", typed " + plural(characters, "character");
    }

    if (keys > 0)
    {
        out += ", " + std::to_string(keys) + (keys == 1 ? " key press" : " key presses");
    }

    if (clicks > 0)
    {
        out += ", " + plural(clicks, "click");
    }

    return out;
}

} // namespace updraft::fleet
