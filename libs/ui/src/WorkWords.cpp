#include "updraft/ui/WorkWords.h"

#include "updraft/base/ProgressText.h"
#include "updraft/qt_convert/QtText.h"

#include <QStringList>

#include <algorithm>
#include <map>

namespace updraft::ui
{

QString WorkWords::stopConsequence(const QJsonObject& work)
{
    if (work.value(u"state").toString() == u"queued")
    {
        return tr("It has not started yet.");
    }

    const QString kind = work.value(u"kind").toString();
    const QString phase = work.value(u"phase").toString();

    if (kind == u"script")
    {
        return tr("What the script has already done stays as it is.");
    }

    if (kind == u"files")
    {
        return action(work) == u"delete" ? tr("What is already deleted stays deleted.")
                                         : tr("What is already done stays as it is.");
    }

    if (kind == u"fetch" || phase == u"download" || phase == u"resolve")
    {
        return tr("Nothing has been installed yet.");
    }

    return tr("What it has changed so far is rolled back.");
}

QJsonArray WorkWords::pieces(const QJsonArray& work, const QJsonObject& progress)
{
    const int job = progress.value(u"job").toInt(-1);

    if (job <= 0 || !forJob(work, job).isEmpty())
    {
        return work;
    }

    QJsonArray all = work;

    all.prepend(QJsonObject
    {
        { QStringLiteral("job"), job },
        { QStringLiteral("kind"), QStringLiteral("install") },
        { QStringLiteral("action"), progress.value(u"kind") },
        { QStringLiteral("product"), progress.value(u"product") },
        { QStringLiteral("version"), progress.value(u"version") },
        { QStringLiteral("state"), QStringLiteral("running") },
        { QStringLiteral("phase"), progress.value(u"phase") }
    });
    return all;
}

QString WorkWords::phaseName(const QString& phase)
{
    static const std::map<QString, const char*> names
    {
        {
            QStringLiteral("resolve"),
            "Looking up the release"
        },
        {
            QStringLiteral("download"),
            "Downloading"
        },
        {
            QStringLiteral("preflight"),
            "Checking disk space"
        },
        {
            QStringLiteral("install"),
            "Installing"
        },
        {
            QStringLiteral("remove"),
            "Removing"
        },
        {
            QStringLiteral("health"),
            "Checking that it works"
        }
    };

    const auto it = names.find(phase);

    return it == names.end() ? phase : tr(it->second);
}

QString WorkWords::progressLine(const QJsonObject& p)
{
    const QString phase = p.value(u"phase").toString();
    QStringList parts{ phaseName(phase) };

    if (phase == u"download" && p.contains(u"total"))
    {
        parts << tr("%1 of %2")
                     .arg(QtText::bytesIec(p.value(u"bytes").toDouble()),
                          QtText::bytesIec(p.value(u"total").toDouble()));
    }

    if (phase == u"install" && p.contains(u"opCount"))
    {
        parts << tr("step %1 of %2").arg(p.value(u"opIndex").toInt() + 1).arg(p.value(u"opCount").toInt());
    }

    const double left = p.value(u"remaining").toDouble(-1);
    if (left >= 1)
    {
        parts << tr("about %1 left").arg(QString::fromStdString(base::ProgressText::duration(left)));
    }
    else if (p.contains(u"elapsed"))
    {
        parts << tr("%1 so far")
                     .arg(QString::fromStdString(base::ProgressText::duration(p.value(u"elapsed").toDouble())));
    }

    return parts.join(QStringLiteral(", "));
}

double WorkWords::overall(const QJsonObject& p)
{
    const int number = p.value(u"number").toInt();
    const int of = p.value(u"of").toInt();

    if (of < 2 || number < 1 || number > of)
    {
        return -1;
    }

    return (number - 1 + std::clamp(p.value(u"progress").toDouble(), 0.0, 1.0)) / of;
}

QString WorkWords::overallLine(const QJsonObject& p)
{
    return overall(p) < 0 ? QString()
                          : tr("All packages: %1 of %2").arg(p.value(u"number").toInt()).arg(p.value(u"of").toInt());
}

bool WorkWords::allows(const QJsonObject& work, const QString& op)
{
    return work.value(u"can").toArray().contains(op);
}

QJsonObject WorkWords::forJob(const QJsonArray& work, int job)
{
    for (const auto& w : work)
    {
        if (job > 0 && w.toObject().value(u"job").toInt(-1) == job)
        {
            return w.toObject();
        }
    }

    return {};
}

QString WorkWords::describe(const QJsonObject& w)
{
    const QString kind = w.value(u"kind").toString();

    if (kind == u"script")
    {
        return tr("Script from the fleet");
    }

    if (kind == u"fetch")
    {
        return tr("Download from the fleet");
    }

    if (kind == u"files")
    {
        return describeFiles(w);
    }

    static const std::map<QString, const char*> actions
    {
        {
            QStringLiteral("install"),
            "Install"
        },
        {
            QStringLiteral("update"),
            "Update"
        },
        {
            QStringLiteral("rollback"),
            "Roll back"
        },
        {
            QStringLiteral("uninstall"),
            "Remove"
        }
    };

    const auto it = actions.find(w.value(u"action").toString());

    return QStringLiteral("%1 %2 %3")
        .arg(it == actions.end() ? tr("Install") : tr(it->second), w.value(u"product").toString(),
             w.value(u"version").toString())
        .trimmed();
}

QString WorkWords::stateText(const QJsonObject& w)
{
    static const std::map<QString, const char*> states
    {
        {
            QStringLiteral("running"),
            "Running"
        },
        {
            QStringLiteral("paused"),
            "Paused"
        },
        {
            QStringLiteral("pausing"),
            "Pausing at the next step"
        },
        {
            QStringLiteral("queued"),
            "Waiting"
        }
    };

    if (w.value(u"away").toBool() && !held(w))
    {
        return tr("Waiting for %1's console").arg(w.value(u"by").toString());
    }

    const auto it = states.find(w.value(u"state").toString());
    QString text = it == states.end() ? w.value(u"state").toString() : tr(it->second);

    if (w.value(u"state").toString() == u"running" && !w.value(u"phase").toString().isEmpty())
    {
        text += QStringLiteral(", ") + phaseName(w.value(u"phase").toString());
    }

    return text;
}

QString WorkWords::describeFiles(const QJsonObject& w)
{
    static const std::map<QString, const char*> words
    {
        {
            QStringLiteral("get"),
            "Sending %1 to %2"
        },
        {
            QStringLiteral("send"),
            "Receiving %1 from %2"
        },
        {
            QStringLiteral("copy"),
            "Copying %1 for %2"
        },
        {
            QStringLiteral("move"),
            "Moving %1 for %2"
        },
        {
            QStringLiteral("make-folder"),
            "Making the folder %1 for %2"
        },
        {
            QStringLiteral("rename"),
            "Renaming %1 for %2"
        },
        {
            QStringLiteral("delete"),
            "Deleting %1 for %2"
        }
    };

    const auto it = words.find(action(w));
    const int more = w.value(u"more").toInt();
    const QString name = w.value(u"name").toString();
    const QString what = more > 0 ? tr("%1 and %2 more").arg(name).arg(more) : name;

    // both at once: a name may have "%2" in it
    return tr(it == words.end() ? "Working on %1 for %2" : it->second).arg(what, w.value(u"by").toString());
}

QString WorkWords::filesLine(const QJsonObject& w)
{
    QStringList parts;
    const double total = w.value(u"total").toDouble();
    const double items = w.value(u"of_items").toDouble();

    if (w.value(u"progress").toDouble(-1) < 0)
    {
        return stateText(w);
    }

    if (total > 0)
    {
        parts << tr("%1 of %2").arg(QtText::bytesIec(w.value(u"bytes").toDouble()), QtText::bytesIec(total));
    }
    else if (items > 0)
    {
        parts << tr("%1 of %2").arg(w.value(u"items").toInteger()).arg(w.value(u"of_items").toInteger());
    }

    if (const double speed = w.value(u"speed").toDouble(); speed > 0 && total > 0 && !held(w))
    {
        parts << tr("%1 a second").arg(QtText::bytesIec(speed));
    }

    if (const double left = w.value(u"remaining").toDouble(-1); left >= 1)
    {
        parts << tr("about %1 left").arg(QString::fromStdString(base::ProgressText::duration(left)));
    }

    return parts.join(QStringLiteral(", "));
}

WorkWords::Files WorkWords::files(const QJsonArray& work)
{
    Files all;
    double sum = 0;

    for (const QJsonValue& v : work)
    {
        const QJsonObject w = v.toObject();
        if (w.value(u"kind").toString() == u"files")
        {
            ++all.count;
            all.running += w.value(u"state").toString() == u"running" ? 1 : 0;
            sum += std::clamp(w.value(u"progress").toDouble(), 0.0, 1.0);
        }
    }

    all.progress = all.count ? sum / all.count : -1;
    return all;
}

bool WorkWords::stopped(const QJsonObject& job)
{
    const QString error = job.value(u"error").toString();

    return error == u"cancelled" || error == u"download: cancelled" || error == u"resolve: cancelled";
}

QString WorkWords::answerText(const QString& op, const QString& error, bool pending)
{
    static const std::map<QString, const char*> refusals
    {
        {
            QStringLiteral("not-stoppable"),
            "it can't be stopped safely at this step (a health check, or a vendor installer that has started)"
        },
        {
            QStringLiteral("not-pausable"),
            "it can't pause at this step"
        },
        {
            QStringLiteral("cannot-pause"),
            "this system cannot pause it"
        },
        {
            QStringLiteral("already-paused"),
            "it is already paused"
        },
        {
            QStringLiteral("not-paused"),
            "it is not paused"
        },
        {
            QStringLiteral("no-job"),
            "it has already ended"
        }
    };

    static const std::map<QString, std::pair<const char*, const char*>> verbs
    {
        {
            QStringLiteral("stop"),
            { "It stops at its next safe point, and its changes are rolled back.", "Stopped." }
        },
        {
            QStringLiteral("pause"),
            { "It will pause at its next safe point.", "Paused." }
        },
        {
            QStringLiteral("resume"),
            { "Resumed.", "Resumed." }
        }
    };

    if (!error.isEmpty())
    {
        const auto found = refusals.find(error);

        return tr("The agent did not %1 it: %2.").arg(op, found == refusals.end() ? error : tr(found->second));
    }

    const auto found = verbs.find(op);

    if (found == verbs.end())
    {
        return {};
    }

    return tr(pending ? found->second.first : found->second.second);
}

QString WorkWords::key(const QJsonObject& w)
{
    return w.value(u"job").toInt(-1) > 0 ? QStringLiteral("job:%1").arg(w.value(u"job").toInt())
                                         : w.value(u"command").toString();
}

} // namespace updraft::ui
