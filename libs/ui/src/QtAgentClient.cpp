#include "updraft/ui/QtAgentClient.h"

#include "updraft/qt_convert/QtJson.h"

namespace updraft::ui
{

using client::TrayText;

std::vector<std::string> QtAgentClient::names(const QStringList& l)
{
    std::vector<std::string> v;

    for (const QString& s : l)
    {
        v.push_back(s.toStdString());
    }

    return v;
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
    client::AgentClient::Listener l;
    l.connectionChanged = [this](bool on)
    {
        emit connectionChanged(on);
    };

    l.statusChanged = [this]
    {
        emit statusChanged();
    };

    l.computerChanged = [this]
    {
        emit computerChanged();
    };

    l.productsChanged = [this]
    {
        emit productsChanged();
    };

    l.progressChanged = [this]
    {
        emit progressChanged();
    };

    l.historyChanged = [this]
    {
        emit historyChanged();
    };

    l.jobsChanged = [this]
    {
        emit jobsChanged();
    };

    l.workChanged = [this]
    {
        emit workChanged();
    };

    l.schedulesChanged = [this]
    {
        emit schedulesChanged();
    };

    l.workAnswered = [this](const std::string& op, const std::string& e, bool pending)
    {
        emit workAnswered(QString::fromStdString(op), QString::fromStdString(e), pending);
    };

    l.jobFinished = [this](const base::Json& r)
    {
        emit jobFinished(object(r));
    };

    l.updateReady = [this](const base::Json& r)
    {
        emit updateReady(object(r));
    };

    l.sessionNotice = [this](const std::string& kind, const std::string& t)
    {
        emit sessionNotice(QString::fromStdString(kind), QString::fromStdString(t));
    };

    l.approvalNeeded = [this](const base::Json& r)
    {
        emit approvalNeeded(object(r));
    };

    l.requestFailed = [this](const std::string& m, const std::string& e)
    {
        emit requestFailed(QString::fromStdString(m), QString::fromStdString(e));
    };

    return l;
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
