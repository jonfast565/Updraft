// +--------------------------------------------------------------------------------------------------+
// | File:        ChecksModel.h                                                                       |
// | Description: What must hold after a script, a row each, checked as it is typed by what reads the |
// |              finished list.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"

#include <QStringList>

namespace updraft::fleet_ui
{

// What must hold after a script, a row each, checked as it is typed by what reads the finished list.
class UPDRAFT_FLEET_UI_EXPORT ChecksModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by whatever has a script")
    Q_PROPERTY(
        updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // name, kind (into kinds), value, hint, problem
    Q_PROPERTY(QStringList kinds READ kinds CONSTANT FINAL)
    Q_PROPERTY(QString whyNotAdd READ whyNotAdd NOTIFY changed FINAL)
public:
    explicit ChecksModel(QObject* parent = nullptr);

    RowsModel* rows() { return &m_shown; }

    static QStringList kinds();
    QString whyNotAdd() const;
    QString problem() const; // of the first row that has one
    QString text() const;    // a line each, for PushPlanner::parseChecks
    void setText(const QString& lines);

    Q_INVOKABLE void add();
    Q_INVOKABLE void remove(const QString& row);
    Q_INVOKABLE void setName(const QString& row, const QString& name);
    Q_INVOKABLE void setKind(const QString& row, int kind);
    Q_INVOKABLE void setValue(const QString& row, const QString& value);

signals:
    void changed();

private:
    struct Row
    {
        QString key;
        QString name;
        QString kind;
        QString value;
    };
    template <class Change>
    void edit(const QString& row, Change change);
    QString problemOf(const Row& r) const;
    static QString line(const Row& r);
    void put();
    QList<Row> m_rows;
    RowsModel m_shown;
    int m_made = 0;
};

} // namespace updraft::fleet_ui
