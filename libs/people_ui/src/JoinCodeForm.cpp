#include "updraft/people_ui/JoinCodeForm.h"

#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"

#include <QClipboard>
#include <QFileDialog>
#include <QGuiApplication>
#include <QPointer>

namespace updraft::fleet_ui
{

JoinCodeForm::JoinCodeForm(JoinDesk* desk, QObject* parent)
    : QObject(parent),
      m_desk(desk)
{
    m_askFile = [](const QString& suggestion)
    {
        return QFileDialog::getSaveFileName(nullptr, tr("Save settings file"), suggestion);
    };

    connect(desk, &JoinDesk::changed, this, &JoinCodeForm::changed);
}

QString JoinCodeForm::rangeProblem(const QString& text, int most)
{
    bool ok = false;
    const int n = text.trimmed().toInt(&ok);

    return ok && n >= 1 && n <= most ? QString() : tr("A number from 1 to %1.").arg(most);
}

// Said before anything is filled in: without them a code could not be made.
QString JoinCodeForm::fixedIn() const
{
    if (!keys::KnownFleet::shared().root())
    {
        return QStringLiteral("main");
    }

    return keys::KeyRing::shared().approver() ? QString() : QStringLiteral("mine");
}

QString JoinCodeForm::missing() const
{
    const QString where = fixedIn();

    return where == u"main"   ? tr("Choose the fleet's root certificate first.")
           : where == u"mine" ? tr("Choose your approval key first.")
                              : QString();
}

QString JoinCodeForm::whyNot() const
{
    if (!missing().isEmpty())
    {
        return missing();
    }

    if (m_busy)
    {
        return tr("Making the code");
    }

    for (const QString& why : { nameProblem(), usesProblem(), daysProblem() })
    {
        if (!why.isEmpty())
        {
            return why;
        }
    }

    return m_old ? whyNotOld() : QString();
}

// The code vouches for the server, so this stops nobody with a client of today.
QString JoinCodeForm::serverNote() const
{
    return m_old && missing().isEmpty() && !m_desk->unlistedServer().isEmpty()
               ? tr("This server has no certificate: clients before 0.44 can't join.")
               : QString();
}

QString JoinCodeForm::whyNotSave() const
{
    return keys::KnownFleet::shared().root() ? QString()
                                             : tr("This computer does not know the fleet's root certificate yet.");
}

void JoinCodeForm::put(QString* field, const QString& text)
{
    if (*field == text)
    {
        return;
    }

    *field = text;

    m_refused.clear();
    emit changed();
}

void JoinCodeForm::setOld(bool old)
{
    if (old == m_old || (old && !whyNotOld().isEmpty()))
    {
        return;
    }

    m_old = old;
    m_refused.clear();
    emit changed();
}

void JoinCodeForm::begin()
{
    close();
    m_uses = QStringLiteral("1");
    m_days = QStringLiteral("7");
    emit changed();
    emit asked();
}

void JoinCodeForm::close()
{
    ++m_turn;

    for (QString* s : { &m_name, &m_code, &m_note, &m_refused })
    {
        s->clear();
    }

    m_old = m_busy = m_noteBad = false;
    emit changed();
    emit finished();
}

void JoinCodeForm::make()
{
    if (!m_code.isEmpty() || !whyNot().isEmpty())
    {
        return;
    }

    keys::MachineDesk::CodeFor what;
    what.uses = uses().trimmed().toInt();
    what.days = m_days.trimmed().toInt();
    what.label = m_name.trimmed().toStdString();
    what.old = m_old;

    m_busy = true;
    m_refused.clear();
    emit changed();

    auto done = [self = QPointer(this), turn = m_turn](const QString& code, const QString& why)
    {
        if (!self || turn != self->m_turn)
        {
            return;
        }

        self->m_busy = false;
        self->m_code = code;
        self->m_refused = why;
        emit self->changed();
    };

    m_desk->newCode(what, std::move(done));
}

void JoinCodeForm::say(const QString& note, bool bad)
{
    m_note = note;
    m_noteBad = bad;
    emit changed();
}

void JoinCodeForm::copy(const QString& text)
{
    if (text.isEmpty())
    {
        return;
    }

    QGuiApplication::clipboard()->setText(text);
    say(tr("Copied."), false);
}

void JoinCodeForm::saveFile()
{
    if (m_code.isEmpty() || !whyNotSave().isEmpty())
    {
        return;
    }

    const int turn = m_turn;
    const QString path = m_askFile(m_old ? QStringLiteral("config.jsn") : QStringLiteral("agent.json"));

    if (path.isEmpty() || turn != m_turn)
    {
        return;
    }

    const QString why = JoinDesk::saveSettings(path, m_desk->settingsFile(m_code, m_old));

    say(why.isEmpty() ? tr("Saved. Whoever has this file can join.") : why, !why.isEmpty());
}

} // namespace updraft::fleet_ui
