#include "updraft/session_ui/DeskReasons.h"

#include <QHash>

namespace updraft::fleet_ui
{

QString DeskReasons::text(const QString& code)
{
    static const QString prepare =
        tr("On Linux, run the script template “Prepare a Linux desktop for remote control” there.");
    static const QHash<QString, QString> words
    {
        {
            "desktop-off",
            tr("The machine's owner has not turned screen sharing on (desktop.enabled in its agent's settings).")
        },
        {
            "control-off",
            tr("The machine's owner allows seeing its screen, but not controlling it (desktop.control).")
        },
        {
            "only-see",
            tr("The person at the machine allowed only seeing the screen.")
        },
        {
            "view-only",
            tr("You don't control the screen.")
        },
        {
            "macros-off",
            tr("The machine's owner does not allow macros (desktop.macros).")
        },
        {
            "relay-host",
            tr("The machine only uses a relay on its own fleet server's address.")
        },
        {
            "busy",
            tr("The machine is already sharing its screen or playing a macro.")
        },
        {
            "no-tray",
            tr("The Updraft app is not running there. Open it on that machine, and let it start at login.")
        },
        {
            "no-user",
            tr("Nobody is logged in at the machine's screen.")
        },
        {
            "locked",
            tr("The machine's screen is locked.")
        },
        {
            "session-unknown",
            tr("The machine cannot tell whether its screen is locked, so it does not share it.")
        },
        {
            "view-unsupported",
            tr("The machine's desktop does not support screen sharing. %1").arg(prepare)
        },
        {
            "control-unsupported",
            tr("The machine's desktop does not support being controlled. %1").arg(prepare)
        },
        {
            "denied",
            tr("The person at the machine said no.")
        },
        {
            "no-answer",
            tr("Nobody at the machine answered.")
        },
        {
            "tray-gone",
            tr("The Updraft app went away on the machine.")
        },
        {
            "no-helper",
            tr("The machine could not share its screen without anybody there.")
        },
        {
            "helper-gone",
            tr("The machine stopped sharing its screen. After signing in or out there, connect again.")
        },
        {
            "session-moved",
            tr("Another person's session came to the machine's screen. Connect again.")
        },
        {
            "ended-here",
            tr("The person at the machine ended it.")
        },
        {
            "ended-by-viewer",
            tr("You ended the session.")
        },
        {
            "expired",
            tr("The time allowed for the session is up.")
        },
        {
            "no-permission",
            tr("The machine's system did not allow it. On a Mac, Updraft must be allowed in Privacy & Security there.")
        },
        {
            "declined",
            tr("The person said no when the machine's desktop asked.")
        },
        {
            "no-interaction",
            tr("The machine's desktop asked too, and control was not allowed there. On GNOME, “Allow Remote Interaction” must be on.")
        },
        {
            "portal-closed",
            tr("The machine's desktop ended the sharing.")
        },
        {
            "capture",
            tr("The machine's screen could not be captured. On old Windows, no DOS program may fill the screen. %1")
                .arg(prepare)
        },
        {
            "disconnected",
            tr("The connection was lost.")
        },
        {
            "timeout",
            tr("The machine stopped answering.")
        },
        {
            "unreachable",
            tr("The desktop relay cannot be reached.")
        },
        {
            "tls",
            tr("The desktop relay's certificate is not trusted.")
        },
        {
            "refused",
            tr("The desktop relay does not know this session any more.")
        },
        {
            "taken",
            tr("Someone else is already in this session.")
        },
        {
            "tampered",
            tr("The connection was tampered with on its way, so it was ended.")
        },
        {
            "protocol",
            tr("The other side sent something this console does not understand.")
        },
        {
            "not-the-machine",
            tr("What answered is not this machine: its signature is wrong. Nothing was sent to it.")
        },
        {
            "codes-differ",
            tr("The codes differ, so what answered was not this machine. Nothing you typed was sent. Someone may be in between: check the fleet server.")
        },
        {
            "interrupted",
            tr("The person at the machine used the mouse or keyboard.")
        },
        {
            "input",
            tr("The machine's system refused the input.")
        },
        {
            "unsupported",
            tr("The two sides have no video format in common.")
        }
    };

    return words.value(code, code.isEmpty() ? tr("The session ended.") : tr("The session ended (%1).").arg(code));
}

} // namespace updraft::fleet_ui
