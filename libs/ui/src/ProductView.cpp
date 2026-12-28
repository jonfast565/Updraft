#include "updraft/ui/ProductView.h"

#include "updraft/base/Version.h"
#include "updraft/ui/Moments.h"

#include <QFileInfo>

namespace updraft::ui
{

using base::Version;
using ui_style::Tone;

QString ProductView::openApplication(const QJsonObject& pending)
{
    return QFileInfo(pending.value(u"app").toString()).completeBaseName();
}

bool ProductView::asks() const
{
    const QString reason = pending().value(u"reason").toString();

    return !pending().isEmpty() && reason != u"rollout" && reason != u"next";
}

QString ProductView::available() const
{
    if (asks())
    {
        return pending().value(u"version").toString();
    }

    const QString text = action();

    return text == u"upgrade" || text == u"install" || text == u"downgrade" ? target() : QString();
}

ProductView::Status ProductView::pendingStatus() const
{
    const QJsonObject object = pending();

    if (object.value(u"reason").toString() == u"in-use")
    {
        return { QObject::tr("Close %1").arg(openApplication(object)), Tone::Warning };
    }

    const QDateTime at = QDateTime::fromString(object.value(u"installAt").toString(), Qt::ISODate);
    if (at.isValid())
    {
        return { QObject::tr("Installs %1").arg(Moments::ahead(at)), Tone::Accent };
    }

    if (!object.value(u"approved").toBool())
    {
        return { QObject::tr("Ready to install"), Tone::Accent };
    }

    return
    {
        object.value(u"when").toString() == u"window" ? QObject::tr("Installs later") : QObject::tr("Installing"),
        Tone::Accent
    };
}

// "Up to date" is said only when the agent compared versions and found them equal: not knowing is not a pass.
ProductView::Status ProductView::status() const
{
    if (asks())
    {
        return pendingStatus();
    }

    if (skipped())
    {
        return { QObject::tr("Skipped %1").arg(target()), Tone::Neutral };
    }

    const QString text = action();

    if (text.isEmpty())
    {
        return { QObject::tr("Not checked yet"), Tone::Neutral };
    }

    if (text == u"upgrade")
    {
        return { QObject::tr("Update available"), Tone::Accent };
    }

    if (text == u"install")
    {
        return { QObject::tr("Not installed"), Tone::Neutral };
    }

    if (text == u"downgrade")
    {
        return { QObject::tr("Going back to %1").arg(target()), Tone::Warning };
    }

    if (text == u"blocked")
    {
        return { waitsForPerson() ? QObject::tr("Waiting for approval") : QObject::tr("Recalled"), Tone::Warning };
    }

    if (staged())
    {
        return { QObject::tr("Not its turn yet"), Tone::Neutral };
    }

    if (target().isEmpty())
    {
        return { QObject::tr("Nothing offered"), Tone::Warning };
    }

    return { QObject::tr("Up to date"), Tone::Success };
}

QString ProductView::detail() const
{
    const QString currentAction = action();
    const QString reason = text(u"reason");

    if (asks() || currentAction.isEmpty())
    {
        return {};
    }

    if (skipped())
    {
        return QObject::tr("A version after %1 will be offered again.").arg(target());
    }

    if (currentAction == u"downgrade")
    {
        return QObject::tr("The installed version was withdrawn; the agent will roll it back.");
    }

    if (waitsForPerson())
    {
        return QObject::tr("An administrator has to allow going back to %1.").arg(target());
    }

    if (currentAction == u"blocked")
    {
        return QObject::tr("The version on offer was withdrawn and there is no safe one before it.");
    }

    if (staged())
    {
        return QObject::tr("A newer version is being released step by step; this computer gets it later.");
    }

    if (!target().isEmpty())
    {
        return {};
    }

    if (reason.startsWith(u"channel "))
    {
        return QObject::tr("There is no channel \"%1\" for %2. Choose another one.").arg(channel(), name());
    }

    if (reason.startsWith(u"product not in policy"))
    {
        return QObject::tr("%1 is not in the update policy.").arg(name());
    }

    return QObject::tr("The update policy names no version for this computer.");
}

QString ProductView::updateHeld() const
{
    if (empty())
    {
        return QObject::tr("Select a product first.");
    }

    const QString text = action();

    if ((text == u"upgrade" || text == u"install") && !target().isEmpty())
    {
        return {};
    }

    if (const QString more = detail(); !more.isEmpty())
    {
        return more;
    }

    return text.isEmpty() ? QObject::tr("Check for updates first.") : QObject::tr("%1 is up to date.").arg(name());
}

QString ProductView::rollBackHeld() const
{
    if (empty())
    {
        return QObject::tr("Select a product first.");
    }

    if (installed().isEmpty())
    {
        return QObject::tr("%1 is not installed.").arg(name());
    }

    const auto was = Version::parse(previous().toStdString());
    const auto now = Version::parse(installed().toStdString());

    if (!was || !now)
    {
        return QObject::tr("There is no earlier version to go back to.");
    }

    if (!(*was < *now))
    {
        return QObject::tr("The version before (%1) is not an earlier one.").arg(previous());
    }

    return {};
}

} // namespace updraft::ui
