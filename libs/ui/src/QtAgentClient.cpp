#include "updraft/ui/QtAgentClient.h"

#include "updraft/qt_convert/QtJson.h"

namespace updraft::ui
{

using client::TrayText;

std::vector<std::string> QtAgentClient::names(const QStringList& l)
{
    std::vector<std::string> list;

    for (const QString& s : l)
    {
        list.push_back(s.toStdString());
    }

    return list;
}

QJsonObject QtAgentClient::object(const base::Json& j)
{
    return QtJson::toQt(j).toObject();
}

QJsonArray QtAgentClient::array(const base::Json& j)
{
    return QtJson::toQt(j).toArray();
}

QtAgentClient::QtAgentClient(const QStringList& candidates, QObject* parent)
    : QObject(parent),
      m_candidates(candidates),
      m_client(m_reactor, names(candidates))
{
    m_client.setListener(listener());
}

QtAgentClient::~QtAgentClient() = default;

client::AgentClient::Listener QtAgentClient::listener()
{
    client::AgentClient::Listener listener;

    listener.connectionChanged = [this](bool on)
    {
        emit connectionChanged(on);
    };

    listener.asked = []
    {
        return ui_style::Working::instance()->begin();
    };

    listener.statusChanged = [this]
    {
        const bool isChecking = m_client.status()["checking"].asBool();
        if (isChecking != bool(m_checking))
        {
            m_checking = isChecking ? ui_style::Working::instance()->begin() : nullptr;
        }

        emit statusChanged();
    };

    listener.computerChanged = [this]
    {
        emit computerChanged();
    };

    listener.productsChanged = [this]
    {
        emit productsChanged();
    };

    listener.progressChanged = [this]
    {
        emit progressChanged();
    };

    listener.historyChanged = [this]
    {
        emit historyChanged();
    };

    listener.jobsChanged = [this]
    {
        emit jobsChanged();
    };

    listener.workChanged = [this]
    {
        emit workChanged();
    };

    listener.schedulesChanged = [this]
    {
        emit schedulesChanged();
    };

    listener.workAnswered = [this](const std::string& op, const std::string& e, bool pending)
    {
        emit workAnswered(QString::fromStdString(op), QString::fromStdString(e), pending);
    };

    listener.jobFinished = [this](const base::Json& r)
    {
        emit jobFinished(object(r));
    };

    listener.updateReady = [this](const base::Json& r)
    {
        emit updateReady(object(r));
    };

    listener.sessionNotice = [this](const std::string& kind, const std::string& t)
    {
        emit sessionNotice(QString::fromStdString(kind), QString::fromStdString(t));
    };

    listener.approvalNeeded = [this](const base::Json& r)
    {
        emit approvalNeeded(object(r));
    };

    listener.requestFailed = [this](const std::string& m, const std::string& e)
    {
        emit requestFailed(QString::fromStdString(m), QString::fromStdString(e));
    };

    return listener;
}

QJsonObject QtAgentClient::status() const
{
    return object(m_client.status());
}

QJsonObject QtAgentClient::computer() const
{
    return object(m_client.computer());
}

QJsonArray QtAgentClient::products() const
{
    return array(m_client.products());
}

QJsonObject QtAgentClient::progress() const
{
    return object(m_client.progress());
}

QJsonObject QtAgentClient::progressNow() const
{
    return object(m_client.progressNow());
}

QJsonArray QtAgentClient::jobs() const
{
    return array(m_client.jobs());
}

QJsonArray QtAgentClient::history() const
{
    return array(m_client.history());
}

QJsonArray QtAgentClient::work() const
{
    return array(m_client.work());
}

QJsonArray QtAgentClient::schedules() const
{
    return array(m_client.schedules());
}

QString QtAgentClient::trayTooltip(client::TrayState s, const QJsonObject& status, const QJsonObject& progress)
{
    return QString::fromStdString(TrayText::tooltip(s, QtJson::fromQt(status), QtJson::fromQt(progress)));
}

QString QtAgentClient::humanEta(double seconds)
{
    return QString::fromStdString(TrayText::humanEta(seconds));
}

QString QtAgentClient::progressTimeText(const QJsonObject& progress)
{
    return QString::fromStdString(TrayText::progressTimeText(QtJson::fromQt(progress)));
}

} // namespace updraft::ui
