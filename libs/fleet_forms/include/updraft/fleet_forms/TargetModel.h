// +--------------------------------------------------------------------------------------------------+
// | File:        TargetModel.h                                                                       |
// | Description: Who something is for.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/RowsModel.h"

namespace updraft::fleet_ui
{

// Who something is for. Nothing is chosen to start with, and a machine that a search hides stays as it is: the count
// says so.
class UPDRAFT_FLEET_FORMS_EXPORT TargetModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by whatever sends")
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed FINAL)
    Q_PROPERTY(
        updraft::quick_style::RowsModel* machines READ machines CONSTANT FINAL) // text, line, ticked: those shown
    Q_PROPERTY(updraft::quick_style::PickModel* groups READ groups CONSTANT FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(bool onlyTicked READ onlyTicked WRITE setOnlyTicked NOTIFY changed FINAL)
    Q_PROPERTY(int ticked READ ticked NOTIFY changed FINAL)
    Q_PROPERTY(int total READ total NOTIFY changed FINAL)
    Q_PROPERTY(bool allShown READ allShown NOTIFY changed FINAL) // every machine shown is ticked
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL)      // "Lobby, Lab host and 3 more"
public:
    enum Kind
    {
        Nobody,
        Chosen,
        Groups,
        Everyone
    };
    Q_ENUM(Kind)
    explicit TargetModel(QObject* parent = nullptr);

    void setMachines(const QJsonArray& machines); // keeps the choice, of those still there
    void choose(const PushTarget& t);
    PushTarget target() const;

    const QJsonArray& known() const { return m_all; }

    int kind() const { return m_kind; }

    void setKind(int kind);

    RowsModel* machines() { return &m_rows; }

    PickModel* groups() { return &m_groups; }

    QString search() const { return m_search; }

    void setSearch(const QString& s);

    bool onlyTicked() const { return m_onlyTicked; }

    void setOnlyTicked(bool on);

    int ticked() const { return int(m_on.size()); }

    int total() const { return int(m_all.size()); }

    bool allShown() const;
    QString text() const;

    Q_INVOKABLE void toggle(const QString& machine);
    Q_INVOKABLE void tickShown(); // all shown, or none of them when all were
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    void put();
    bool shows(const QJsonObject& m) const;
    QStringList chosenNames() const;
    Kind m_kind = Nobody;
    QJsonArray m_all;
    QStringList m_on;
    RowsModel m_rows;
    PickModel m_groups;
    QString m_search;
    bool m_onlyTicked = false;
};

} // namespace updraft::fleet_ui
