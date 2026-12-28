#include "updraft/setup_ui/SetupQuestion.h"

#include <QHash>
#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <utility>

namespace updraft::setup_ui
{

std::string SetupQuestion::ask(const std::string& type, const std::string& text, const std::string& standard)
{
    const auto pending = std::make_shared<std::promise<std::string>>();
    auto answer = pending->get_future();

    auto askQuestion = [this, pending, t = QString::fromStdString(type), words = QString::fromStdString(text),
                        sd = QString::fromStdString(standard)]
    {
        show(t, words, sd, pending);
    };

    QMetaObject::invokeMethod(this, std::move(askQuestion), Qt::QueuedConnection);

    // the window may go while this waits, before or after it has shown the question
    while (answer.wait_for(std::chrono::milliseconds(50)) != std::future_status::ready)
    {
        if (m_over)
        {
            return standard;
        }
    }

    return answer.get();
}

void SetupQuestion::giveUp()
{
    m_over = true;

    if (open())
    {
        settle(m_fallback);
    }
}

// By the script's type: "MB_YESNO|MB_ICONQUESTION".
QStringList SetupQuestion::idsOf(const QString& type)
{
    static const QHash<QString, QStringList> known
    {
        {
            "MB_OK",
            { "IDOK" }
        },
        {
            "MB_OKCANCEL",
            { "IDOK", "IDCANCEL" }
        },
        {
            "MB_YESNO",
            { "IDYES", "IDNO" }
        },
        {
            "MB_YESNOCANCEL",
            { "IDYES", "IDNO", "IDCANCEL" }
        },
        {
            "MB_RETRYCANCEL",
            { "IDRETRY", "IDCANCEL" }
        },
        {
            "MB_ABORTRETRYIGNORE",
            { "IDABORT", "IDRETRY", "IDIGNORE" }
        }
    };

    return known.value(type.section(u'|', 0, 0).toUpper(), { QStringLiteral("IDYES"), QStringLiteral("IDNO") });
}

QString SetupQuestion::labelOf(const QString& id)
{
    if (id == u"IDOK")
    {
        return QObject::tr("OK");
    }

    if (id == u"IDCANCEL")
    {
        return QObject::tr("Cancel");
    }

    if (id == u"IDYES")
    {
        return QObject::tr("Yes");
    }

    if (id == u"IDNO")
    {
        return QObject::tr("No");
    }

    if (id == u"IDRETRY")
    {
        return QObject::tr("Retry");
    }

    if (id == u"IDABORT")
    {
        return QObject::tr("Abort");
    }

    return QObject::tr("Ignore");
}

QStringList SetupQuestion::answers() const
{
    QStringList out;

    for (const QString& id : m_ids)
    {
        out << labelOf(id);
    }

    return out;
}

void SetupQuestion::show(const QString& type, const QString& text, const QString& standard, const Pending& pending)
{
    if (m_over)
    {
        return;
    }

    m_pending = pending;
    m_text = text;
    m_fallback = standard;
    m_ids = idsOf(type);
    m_standard = std::max(0, int(m_ids.indexOf(standard.toUpper())));
    emit changed();
}

void SetupQuestion::settle(const QString& id)
{
    const Pending pending = std::exchange(m_pending, nullptr);

    pending->set_value(id.toStdString());
    emit changed();
}

void SetupQuestion::answer(int index)
{
    if (open() && index >= 0 && index < m_ids.size())
    {
        settle(m_ids[index]);
    }
}

void SetupQuestion::dismiss()
{
    if (!open())
    {
        return;
    }

    for (const QString& id : { QStringLiteral("IDCANCEL"), QStringLiteral("IDNO"), QStringLiteral("IDOK") })
    {
        if (m_ids.contains(id))
        {
            return settle(id);
        }
    }

    settle(m_fallback);
}

} // namespace updraft::setup_ui
