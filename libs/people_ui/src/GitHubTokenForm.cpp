#include "updraft/people_ui/GitHubTokenForm.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"

#include <QJsonDocument>
#include <QPointer>

#include <algorithm>

namespace updraft::fleet_ui
{

namespace
{

const QString kPath = QStringLiteral("/admin/releases/source");

}

GitHubTokenForm::GitHubTokenForm(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core)
{}

void GitHubTokenForm::load()
{
    if (!m_core->client()->configured() || !m_core->session()->gate()->may("admin"))
    {
        return empty();
    }

    auto done = [this, self = QPointer(this)](int status, const QJsonObject& answer)
    {
        if (!self || !m_core->client()->configured())
        {
            return;
        }

        m_known = status == 200;
        m_there = answer[u"token_set"].toBool();
        m_trouble = m_known ? QString() : ServerReason::text(status, answer[u"message"].toString());
        emit changed();
    };

    m_core->client()->request("GET", kPath, {}, std::move(done));
}

void GitHubTokenForm::empty()
{
    m_known = m_there = false;
    m_trouble.clear();
    emit changed();
}

QString GitHubTokenForm::line() const
{
    if (!m_core->client()->configured())
    {
        return {};
    }

    return !m_known ? tr("Not known") : m_there ? tr("Set") : tr("Not set");
}

QString GitHubTokenForm::whyNot() const
{
    if (const RoleGate* gate = m_core->session()->gate(); !gate->may("admin"))
    {
        return gate->why("admin");
    }

    return !m_trouble.isEmpty() ? m_trouble : m_known ? QString() : tr("Reading the server's settings.");
}

QString GitHubTokenForm::problem(const QString& token) const
{
    const auto isPlain = [](QChar c)
    {
        return c > u' ' && c.unicode() < 0x7f;
    };

    return std::ranges::all_of(token.trimmed(), isPlain) ? QString() : tr("A token is one word.");
}

void GitHubTokenForm::begin()
{
    m_refused.clear();
    emit changed();
    emit asked();
}

void GitHubTokenForm::save(const QString& token)
{
    if (!token.trimmed().isEmpty() && problem(token).isEmpty())
    {
        put(token.trimmed());
    }
}

void GitHubTokenForm::remove()
{
    if (!m_ask)
    {
        return;
    }

    const auto yes = [this]
    {
        put({});
    };

    m_ask({ tr("Remove the GitHub token?"), tr("The server can no longer read private repositories."), tr("Remove") },
          yes);
}

void GitHubTokenForm::put(const QString& token)
{
    if (m_busy || !whyNot().isEmpty())
    {
        return;
    }

    m_busy = true;
    m_refused.clear();
    emit changed();

    auto done = [this, self = QPointer(this), removes = token.isEmpty()](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        m_busy = false;
        m_refused = status == 200 ? QString() : ServerReason::text(status, answer[u"message"].toString());

        if (status == 200)
        {
            m_there = answer[u"token_set"].toBool();
            emit finished();
        }
        else if (removes) // no sheet that could say it
        {
            m_core->showNotice(m_refused, ui_style::Tone::Danger);
        }

        emit changed();
    };

    m_core->client()->request(
        "PUT", kPath, QJsonDocument(QJsonObject{ { "token", token } }).toJson(QJsonDocument::Compact), std::move(done));
}

} // namespace updraft::fleet_ui
