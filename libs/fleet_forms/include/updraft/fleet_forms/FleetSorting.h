// +--------------------------------------------------------------------------------------------------+
// | File:        FleetSorting.h                                                                      |
// | Description: What the machines are sorted by, as the fleet server has it: categories with their  |
// |              values, and smart groups.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/fleet/SmartGroups.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/SessionController.h"

#include <QHash>
#include <QMap>

#include <functional>

namespace updraft::fleet_ui
{

// What the machines are sorted by, as the fleet server has it: categories with their values, and smart groups. A list
// is changed as a whole; when somebody else changed it meanwhile the server says so, and theirs is loaded.
class UPDRAFT_FLEET_FORMS_EXPORT FleetSorting : public QObject
{
    Q_OBJECT
public:
    using Done = std::function<void(const QString& why)>; // "" when it was taken
    FleetSorting(QtFleetClient* client, SessionController* session, QObject* parent = nullptr);

    void load();

    bool known() const { return m_gotCategories && m_gotGroups; }

    const QString& problem() const { return m_problem; } // why it is not known

    const fleet::MachineCategories& categories() const { return m_categories; }

    const fleet::SmartGroups& groups() const { return m_groups; }

    int machines(const QString& tag) const { return m_counts.value(tag); }

    const QMap<QString, int>& loose() const
    {
        return m_loose;
    } // tags that look like a value and are none, and on how many machines

    QString label(const QString& tag) const { return QString::fromStdString(m_categories.label(tag.toStdString())); }

    QStringList labels(const QStringList& tags) const; // values first, in the order of the categories

    bool isValue(const QString& tag) const { return m_categories.value(tag.toStdString()); }

    // Values steer what the server approves, so an admin changes them. "" or why this one can't.
    QString whyNotApprove() const;
    void saveCategories(const base::Json& list, Done done);
    void saveGroups(const base::Json& list, Done done);
    void setValues(const QStringList& machines, const base::Json& set, Done done); // {"role": "kiosk", "site": null}

signals:
    void changed();

private:
    static QString q(const std::string& s);

    void ask(const char* path, std::function<void(const base::Json&)> take);
    void answered(const QString& key, int status, const QJsonObject& body,
                  const std::function<void(const base::Json&)>& take);
    void send(const QByteArray& method, const char* path, const base::Json& body, Done done);
    void forget();
    QtFleetClient* m_client;
    SessionController* m_session;
    LiveTimer m_live;
    fleet::MachineCategories m_categories;
    fleet::SmartGroups m_groups;
    base::Json m_categoriesRevision;
    base::Json m_groupsRevision;
    QHash<QString, int> m_counts;
    QMap<QString, int> m_loose;
    QHash<QString, QByteArray> m_last; // the answers, to say only what is new
    QString m_problem;
    bool m_gotCategories = false;
    bool m_gotGroups = false;
};

} // namespace updraft::fleet_ui
