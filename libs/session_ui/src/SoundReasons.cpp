#include "updraft/session_ui/SoundReasons.h"

#include <QHash>

namespace updraft::fleet_ui
{

QString SoundReasons::text(const QString& code)
{
    static const QHash<QString, QString> words
    {
        {
            "sound-off",
            tr("The machine's owner has not turned sound on (desktop.sound).")
        },
        {
            "mic-off",
            tr("The machine's owner does not allow its microphone (desktop.microphone).")
        },
        {
            "only-see",
            tr("The person at the machine allowed only seeing the screen.")
        },
        {
            "unattended",
            tr("Nobody is there who could allow it.")
        },
        {
            "sound-unsupported",
            tr("The machine's system can't do this.")
        },
        {
            "no-device",
            tr("The machine has no device for it.")
        },
        {
            "no-permission",
            tr("The machine's system did not allow it. On a Mac, Updraft needs Screen Recording in Privacy & Security.")
        },
        {
            "mic-permission",
            tr("The machine's system did not allow its microphone: see Privacy & Security there.")
        },
        {
            "mic-asked",
            tr("The machine's system is asking there now. Try again once it was allowed.")
        },
        {
            "mic-denied",
            tr("The person at the machine said no to the microphone.")
        },
        {
            "mic-ended",
            tr("The person at the machine turned the microphone off.")
        },
        {
            "my-no-device",
            tr("This computer has no device for it.")
        },
        {
            "my-sound-unsupported",
            tr("This computer's system can't do this.")
        },
        {
            "my-mic-permission",
            tr("This computer does not let Updraft Fleet use the microphone: see its privacy settings.")
        },
        {
            "my-mic-asked",
            tr("Allow the microphone on this computer, then turn it on again.")
        }
    };

    return code.isEmpty() ? QString() : words.value(code, tr("Sound does not work (%1).").arg(code.left(40)));
}

} // namespace updraft::fleet_ui
