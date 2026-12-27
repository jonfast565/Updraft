#include "updraft/fleet_ui/FleetSorting.h"

#include "updraft/fleet_ui/ServerReason.h"

#include <QJsonDocument>
#include <QPointer>

namespace updraft::fleet_ui
{

using base::Json;
using fleet::MachineCategories;
using fleet::SmartGroups;

namespace
{

constexpr const char *kCategories = "/admin/machine-categories", *kValues = "/admin/machine-categories/values",
                     *kGroups = "/admin/smart-groups";

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

}

FleetSorting::FleetSorting(QtFleetClient* client, SessionController* session, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_session(session),
      m_live(client)
{
    m_live.setTopics({ QStringLiteral("sorting") });
    m_live.setInterval(60000);
    connect(&m_live, &LiveTimer::timeout, this, &FleetSorting::load);
    const auto begin = [this]
    {
        if (m_live.isActive())
        {
            return;
        }

        m_live.start();
        load();
    };

    connect(client, &QtFleetClient::connectionChanged, this,
            [begin](bool ok)
            {
                if (ok)
                {
                    begin();
                }
            });
    connect(session, &SessionController::changed, this,
            [this, begin]
            {
                if (m_session->session())
                {
                    begin();
                }
            }); // the next person on the same connection
    connect(session, &SessionController::forgotten, this, &FleetSorting::forget);
    connect(session, &SessionController::changed, this, &FleetSorting::changed);
}

void FleetSorting::forget()
{
    m_live.stop();
    m_categories = {};
    m_groups = {};
    m_counts.clear();
    m_loose.clear();
    m_problem.clear();
    m_gotCategories = m_gotGroups = false;
    m_last.clear();
    emit changed();
}

// A timer asks, so it does not keep the session alive.
void FleetSorting::ask(const char* path, std::function<void(const Json&)> take)
{
    m_client->poll(QString::fromLatin1(path),
                   [self = QPointer(this), take = std::move(take),
                    key = QString::fromLatin1(path)](int status, const QJsonObject& body)
                   {
                       if (!self || !self->m_live.isActive())
                       {
                           return;
                       }

                       const QByteArray text =
                           QByteArray::number(status) + QJsonDocument(body).toJson(QJsonDocument::Compact);

                       if (self->m_last.value(key) == text)
                       {
                           return;
                       }

                       self->m_last.insert(key, text);
                       self->m_problem =
                           status == 200 ? QString() : ServerReason::text(status, body.value(u"message").toString());

                       if (status == 200)
                       {
                           take(*Json::parse(text.mid(3).toStdString()));
                       }

                       emit self->changed();
                   });
}

void FleetSorting::load()
{
    ask(kCategories,
        [this](const Json& body)
        {
            std::string why;
            auto list = MachineCategories::parse(body["categories"], &why);

            if (!list)
            {
                m_problem = tr("The server's answer can't be used: %1.").arg(q(why));
                return;
            }

            m_categories = std::move(*list);
            m_categoriesRevision = body["revision"];
            m_counts.clear();
            m_loose.clear();

            for (const auto& [tag, n] : body["machines"].object())
            {
                m_counts.insert(q(tag), int(n.asInt()));
            }

            for (const auto& [tag, n] : body["loose"].object())
            {
                m_loose.insert(q(tag), int(n.asInt()));
            }

            m_gotCategories = true;
        });
    ask(kGroups,
        [this](const Json& body)
        {
            std::string why;
            auto list = SmartGroups::parse(body["groups"], &why);

            if (!list)
            {
                m_problem = tr("The server's answer can't be used: %1.").arg(q(why));
                return;
            }

            m_groups = std::move(*list);
            m_groupsRevision = body["revision"];
            m_gotGroups = true;
        });
}

QStringList FleetSorting::labels(const QStringList& tags) const
{
    std::vector<std::string> all;

    for (const QString& t : tags)
    {
        all.push_back(t.toStdString());
    }

    QStringList out;

    for (const std::string& v : m_categories.valuesIn(all))
    {
        out << q(m_categories.label(v));
    }

    for (const QString& t : tags)
    {
        if (!isValue(t))
        {
            out << t;
        }
    }

    return out;
}

QString FleetSorting::whyNotApprove() const
{
    const auto& s = m_session->session();

    if (!s)
    {
        return {};
    }

    if (!s->may("admin"))
    {
        return m_session->gate()->why("admin");
    }

    return s->shared ? tr("Sign in with an account of your own for this.") : QString();
}

void FleetSorting::send(const QByteArray& method, const char* path, const Json& body, Done done)
{
    m_client->request(method, QString::fromLatin1(path), QByteArray::fromStdString(body.dump()),
                      [self = QPointer(this), done = std::move(done)](int status, const QJsonObject& answer)
                      {
                          if (!self)
                          {
                              return;
                          }

                          done(status == 200 ? QString()
                                             : ServerReason::text(status, answer.value(u"message").toString()));
                          self->load();
                          self->m_client->refresh();
                      });
}

void FleetSorting::saveCategories(const Json& list, Done done)
{
    send("PUT", kCategories, Json().set("categories", list).set("revision", m_categoriesRevision), std::move(done));
}

void FleetSorting::saveGroups(const Json& list, Done done)
{
    send("PUT", kGroups, Json().set("groups", list).set("revision", m_groupsRevision), std::move(done));
}

void FleetSorting::setValues(const QStringList& machines, const Json& set, Done done)
{
    Json ids = Json::Array{};

    for (const QString& id : machines)
    {
        ids.push(id.toStdString());
    }

    send("POST", kValues, Json().set("machines", std::move(ids)).set("set", set), std::move(done));
}

} // namespace updraft::fleet_ui
