#pragma once
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/RowsModel.h"

#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui {

// Tags of one machine or several, and for one its note, while they are being changed. Which machines was fixed when it began.
class UPDRAFT_FLEET_UI_EXPORT MachineAbout : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by MachinesDesk")
    Q_PROPERTY(updraft::fleet_ui::RowsModel *tags READ tags CONSTANT FINAL)   // text, change (Kept, Added, Removed)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(bool several READ several NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)
    Q_PROPERTY(bool different READ different NOTIFY changed FINAL)            // some tag is added or taken away
public:
    enum State { Kept, Added, Removed };
    Q_ENUM(State)
    explicit MachineAbout(ConsoleCore *core, QObject *parent = nullptr);
    void begin(const QStringList &machines);
    RowsModel *tags() { return &m_rows; }
    QString title() const;
    bool several() const { return m_machines.size() > 1; }
    QString note() const { return several() || m_machines.isEmpty() ? QString() : m_machines[0].toObject().value(u"note").toString(); }
    bool different() const { return !of(Added).isEmpty() || !of(Removed).isEmpty(); }

    Q_INVOKABLE QStringList suggestions(const QString &typed) const;          // in use elsewhere, and not here
    Q_INVOKABLE QString tagProblem(const QString &typed) const;
    Q_INVOKABLE bool add(const QString &typed);
    Q_INVOKABLE void flip(const QString &tag);                                // away, or back again
    Q_INVOKABLE QString noteProblem(const QString &note) const;
    Q_INVOKABLE void save(const QString &note);

signals:
    void asked();
    void changed();

private:
    struct Tag { QString name; int on = 0; State state = Kept; };
    QStringList of(State s) const;
    void put();
    ConsoleCore *m_core;
    QJsonArray m_machines;
    QList<Tag> m_tags;
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui
