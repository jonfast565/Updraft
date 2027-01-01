#include "ConsoleLinks.h"

#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/PrivateScripts.h"

namespace updraft::fleet_ui
{

using ui_style::Tone;

ScriptDesk::Console ConsoleLinks::ofScripts(ConsoleCore* core)
{
    ScriptDesk::Console console;

    console.send = [core](const fleet::Command& command, const keys::KeyRef& key, const PrivateScripts::To& to,
                          PushController::Done done)
    {
        const BuiltCommand ready = core->sender()->needsTwo(command.action)
                                       ? fleet::CommandBuilder::byTwoPeople({ command, {} })
                                       : BuiltCommand{ command, {} };

        if (!ready.command)
        {
            return done(false, QString::fromStdString(ready.error));
        }

        core->sender()->sendCommand(*ready.command, key, std::move(done), to);
    };

    console.privately = core->privateScripts();

    console.lastSerial = [core]
    {
        return core->sender()->lastSerial();
    };

    console.control = [core](const BuiltCommand& built, const QString& summary)
    {
        core->sender()->requestControl(built, summary);
    };

    console.lastKey = [core]
    {
        return core->sender()->lastKey();
    };

    console.rememberKey = [core](const keys::KeyRef& key)
    {
        core->sender()->rememberKey(key);
    };

    console.stage = [core](const rollout::Plan& plan, std::function<void()> saved)
    {
        core->stage(plan, std::move(saved));
    };

    console.notice = [core](const QString& text, Tone tone)
    {
        core->showNotice(text, tone);
    };

    console.named = [core](const QString& command, const QString& name)
    {
        core->scriptNames().remember(command, name);
    };

    console.selectedMachines = [core]
    {
        return core->selectedMachines();
    };

    return console;
}

PushAgain::Console ConsoleLinks::ofPushes(ConsoleCore* core)
{
    PushAgain::Console console;

    console.confirm = [core](const BuiltCommand& built, const QString& summary)
    {
        core->sender()->requestControl(built, summary, {}, {}, true);
    };

    console.script = [core](const ScriptRunRequest& request)
    {
        core->scriptDesk()->offer(request);
    };

    console.needsTwo = [core](fleet::CommandAction action)
    {
        return core->sender()->needsTwo(action);
    };

    console.lastSerial = [core]
    {
        return core->sender()->lastSerial();
    };

    console.notice = [core](const QString& text, Tone tone)
    {
        core->showNotice(text, tone);
    };

    console.open = [core](const fleet::Command& command)
    {
        return core->privateScripts()->open(command);
    };

    console.openFiles = [core](const fleet::Command& command)
    {
        return core->privateScripts()->openFiles(command);
    };

    console.files = [core](const files::Operation& op, const PushTarget& target)
    {
        core->openFiles(op, target);
    };

    console.nameOf = [core](const QString& command)
    {
        return core->scriptNames().of(command);
    };

    console.trust = [core]
    {
        return core->fleetTrust()->trust();
    };

    return console;
}

} // namespace updraft::fleet_ui
