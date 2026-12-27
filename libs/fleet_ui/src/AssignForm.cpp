#include "updraft/fleet_ui/AssignForm.h"

#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/qt_convert/QtText.h"

#include <QJsonDocument>

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using fleet::MachineSelector;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString machines(qsizetype n)
{
    return n == 1 ? AssignForm::tr("1 machine") : AssignForm::tr("%1 machines").arg(n);
}

}

AssignForm::AssignForm(ConsoleCore* core, CatalogStore* store, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(store),
      m_packages(
          [](const QString&)
          {
              return tr("Not in the catalogue.");
          })
{
    m_packages.setNames(
        [this](const QString& id)
        {
            const auto* p = m_store->catalog().find(id.toStdString());
            return p ? q(p->name) : id;
        });
    m_soon.setSingleShot(true);
    m_soon.setInterval(250);
    connect(&m_soon, &QTimer::timeout, this, &AssignForm::count);
    connect(&m_packages, &PickModel::changed, this, &AssignForm::changed);
    connect(&m_include, &SelectorModel::changed, this, &AssignForm::touched);
    connect(&m_except, &SelectorModel::changed, this, &AssignForm::touched);
    const auto again = [this]
    {
        if (m_open)
        {
            offer();
        }
    };

    connect(store, &CatalogStore::changed, this, again);
    connect(core->sorting(), &FleetSorting::changed, this, again);
    connect(core->client(), &QtFleetClient::machinesChanged, this, again);
}

void AssignForm::offer()
{
    QStringList ids;

    for (const auto& p : m_store->catalog().packages)
    {
        if (const auto g = Grant::parse(p.grant, nullptr); g && g->kind != Grant::Kind::Withdrawn)
        {
            ids << q(p.id);
        }
    }

    m_packages.offer(ids);

    for (SelectorModel* m : { &m_include, &m_except })
    {
        m->offer(m_core->client()->machines(), *m_core->sorting());
    }
}

void AssignForm::begin(const QString& package)
{
    ++m_turn;
    m_open = true;
    m_sending = m_leavesOut = m_standing = m_required = false;
    m_kind = Nobody;
    m_collection = m_refused = QString();
    m_packages.choose(package.isEmpty() ? QStringList() : QStringList{ package });
    m_include.choose({});
    m_except.choose({});
    offer();
    touched();
    emit asked();
}

void AssignForm::close()
{
    ++m_turn;
    m_open = false;
    m_soon.stop();
}

QStringList AssignForm::collections() const
{
    QStringList out{ tr("Single packages") };

    for (const auto& c : m_store->catalog().collections)
    {
        out << tr("Collection: %1").arg(q(c.name));
    }

    return out;
}

int AssignForm::collection() const
{
    const auto& all = m_store->catalog().collections;
    const auto it = std::find_if(all.begin(), all.end(),
                                 [id = m_collection.toStdString()](const auto& c)
                                 {
                                     return c.id == id;
                                 });
    return it == all.end() ? 0 : int(it - all.begin()) + 1;
}

void AssignForm::setCollection(int at)
{
    const auto& all = m_store->catalog().collections;
    m_collection = at >= 1 && at <= int(all.size()) ? q(all[std::size_t(at - 1)].id) : QString();
    emit changed();
}

void AssignForm::setKind(int kind)
{
    if (kind == m_kind || kind < Nobody || kind > Everyone)
    {
        return;
    }

    m_kind = Kind(kind);
    touched();
}

void AssignForm::setLeavesOut(bool on)
{
    m_leavesOut = on;
    touched();
}

void AssignForm::setStanding(bool on)
{
    m_standing = on;
    m_refused.clear();
    emit changed();
}

void AssignForm::setRequired(bool on)
{
    m_required = on;
    emit changed();
}

// ---- how many it reaches

MachineSelector AssignForm::target() const
{
    MachineSelector s;

    if (m_kind == Everyone)
    {
        s.include.all = true;
    }

    if (m_kind == Chosen)
    {
        s.include = m_include.part();
    }

    if (m_leavesOut)
    {
        s.except = m_except.part();
    }

    return s;
}

void AssignForm::touched()
{
    m_refused.clear();

    if (const MachineSelector now = target(); !m_known || !(now == m_counted))
    {
        m_known = false;
        m_problem.clear();

        if (now.include.empty())
        {
            m_soon.stop();
        }
        else if (m_open)
        {
            m_soon.start();
        }
    }

    emit changed();
}

void AssignForm::count()
{
    const MachineSelector what = target();

    if (what.include.empty())
    {
        return;
    }

    m_core->client()->request("POST", QStringLiteral("/admin/assignments/preview"),
                              QByteArray::fromStdString(Json().set("target", what.toJson()).dump()),
                              [self = QPointer(this), what, turn = m_turn](int status, const QJsonObject& answer)
                              {
                                  if (!self || turn != self->m_turn || !(self->target() == what))
                                  {
                                      return;
                                  }

                                  self->m_problem =
                                      status == 200 ? QString()
                                                    : ServerReason::text(status, answer.value(u"message").toString());
                                  self->m_known = status == 200;
                                  self->m_counted = what;
                                  self->m_reached.clear();

                                  for (const QJsonValue& m : answer.value(u"machines").toArray())
                                  {
                                      self->m_reached << m.toString();
                                  }

                                  self->m_undetermined = answer.value(u"undetermined").toInt();
                                  emit self->changed();
                              });
}

QString AssignForm::reach() const
{
    if (!m_problem.isEmpty())
    {
        return m_problem;
    }

    if (!m_known)
    {
        return target().include.empty() ? QString() : tr("Counting…");
    }

    if (m_reached.isEmpty())
    {
        return tr("No machine matches now.");
    }

    MachineSelector::Part these;
    these.machines = QtText::toStd(m_reached);
    return tr("%1: %2").arg(machines(m_reached.size()),
                            SelectorModel::said(these, m_core->client()->machines(), *m_core->sorting()));
}

QString AssignForm::unsure() const
{
    if (!m_known || m_undetermined == 0)
    {
        return {};
    }

    return m_undetermined == 1 ? tr("1 machine can't be checked and is left out.")
                               : tr("%1 machines can't be checked and are left out.").arg(m_undetermined);
}

QString AssignForm::verb() const
{
    return m_known && !m_reached.isEmpty() ? tr("Assign to %1").arg(machines(m_reached.size())) : tr("Assign");
}

QString AssignForm::whyNot() const
{
    if (const QString why = m_core->sorting()->whyNotApprove(); !why.isEmpty())
    {
        return why;
    }

    if (m_collection.isEmpty() && m_packages.count() == 0)
    {
        return tr("Choose the software.");
    }

    if (target().include.empty())
    {
        return tr("Say which machines get it.");
    }

    if (!m_problem.isEmpty())
    {
        return tr("Something above is not right.");
    }

    if (!m_known)
    {
        return tr("Counting the machines.");
    }

    if (m_reached.isEmpty() && !m_standing)
    {
        return tr("No machine matches now.");
    }

    return m_sending ? tr("Being saved.") : QString();
}

void AssignForm::save()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    Json body = Json()
                    .set("target", m_counted.toJson())
                    .set("standing", m_standing)
                    .set("required", required())
                    .set("reach", std::int64_t(m_reached.size()));

    if (m_collection.isEmpty())
    {
        Json ids = Json::Array{};

        for (const QString& id : m_packages.chosen())
        {
            ids.push(id.toStdString());
        }

        body.set("packages", std::move(ids));
    }
    else
    {
        body.set("collection", m_collection.toStdString());
    }

    m_sending = true;
    emit changed();
    m_core->client()->request("POST", QStringLiteral("/admin/assignments"), QByteArray::fromStdString(body.dump()),
                              [self = QPointer(this), turn = m_turn](int status, const QJsonObject& answer)
                              {
                                  if (!self || turn != self->m_turn)
                                  {
                                      return;
                                  }

                                  self->m_sending = false;
                                  self->m_refused =
                                      status == 200 ? QString()
                                                    : ServerReason::text(status, answer.value(u"message").toString());

                                  if (status == 200)
                                  {
                                      emit self->changed();
                                      emit self->finished(answer.value(u"id").toInteger());
                                      return;
                                  }

                                  self->m_known = false; // it may reach others by now
                                  self->m_soon.start();
                                  emit self->changed();
                              });
}

} // namespace updraft::fleet_ui
