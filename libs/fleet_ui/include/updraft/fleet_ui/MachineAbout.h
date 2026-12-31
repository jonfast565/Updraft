// +--------------------------------------------------------------------------------------------------+
// | File:        MachineAbout.h                                                                      |
// | Description: Tags and category values of one machine or several, and for one its note, while     |
// |              they are being changed.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_forms/FleetSorting.h"

#include <QtQml/qqmlregistration.h>
#include "updraft/keys/State.h"

namespace updraft::fleet_ui
{

// Tags and category values of one machine or several, and for one its note, while they are being changed. Which
// machines was fixed when it began.
class UPDRAFT_FLEET_UI_EXPORT MachineAbout : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachinesDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* tags READ tags CONSTANT FINAL) // text, change (Kept, Added, Removed)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(bool several READ several NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
    Q_PROPERTY(
        bool different READ different NOTIFY changed FINAL) // some tag is added or taken away, or a value is another
    // The categories that have values: name, options, at. The first option says that they differ now, when they do.
    Q_PROPERTY(updraft::quick_style::RowsModel* values READ values CONSTANT FINAL)
    Q_PROPERTY(QString whyNotValues READ whyNotValues NOTIFY changed FINAL)
public:
    enum State
    {
        Kept,
        Added,
        Removed
    };
    Q_ENUM(State)
    explicit MachineAbout(ConsoleCore* core, QObject* parent = nullptr);
    void begin(const QStringList& machines);

    RowsModel* tags() { return &m_rows; }

    QString title() const;

    bool several() const { return m_machines.size() > 1; }

    QString note() const
    {
        return several() || m_machines.isEmpty() ? QString() : m_machines[0].toObject().value(u"note").toString();
    }

    bool different() const { return !of(Added).isEmpty() || !of(Removed).isEmpty() || !m_set.isEmpty(); }

    RowsModel* values() { return &m_values; }

    QString whyNotValues() const { return m_core->sorting()->whyNotApprove(); }

    Q_INVOKABLE QStringList suggestions(const QString& typed) const; // in use elsewhere, and not here
    Q_INVOKABLE QString tagProblem(const QString& typed) const;
    Q_INVOKABLE bool add(const QString& typed);
    Q_INVOKABLE void flip(const QString& tag); // away, or back again
    Q_INVOKABLE void setValue(const QString& category, int option);
    Q_INVOKABLE QString noteProblem(const QString& note) const;
    Q_INVOKABLE void save(const QString& note);

signals:
    void asked();
    void changed();

private:
    struct Tag
    {
        QString name;
        int on = 0;
        State state = Kept;
    };

    QStringList of(State s) const;
    void put();
    void putValues();
    void saveTags(const QString& note);
    QStringList ids() const;
    using Category = fleet::MachineCategories::Category;
    // Where they stand now: the place of the value all of them have, 0 = none has one, -1 = they differ.
    int now(const Category& c) const;
    ConsoleCore* m_core;
    QJsonArray m_machines;
    QList<Tag> m_tags;
    QMap<QString, int> m_set; // category: the new value's place, 0 = not set
    RowsModel m_rows;
    RowsModel m_values;
};

} // namespace updraft::fleet_ui
