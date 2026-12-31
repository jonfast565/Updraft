// +--------------------------------------------------------------------------------------------------+
// | File:        ManageList.h                                                                        |
// | Description: The services or the processes of one machine as a table: searched, sorted, one of   |
// |              them chosen, and what can be done with that one.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/fleet_forms/RowsModel.h"

#include <QHash>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <string>
#include <QList>
#include <QObject>
#include <QString>

namespace updraft::fleet_ui
{

// The services or the processes of one machine as a table: searched, sorted, one of them chosen, and what can be done
// with that one.
class UPDRAFT_SESSION_UI_EXPORT ManageList : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ManageDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // cells, tone
    Q_PROPERTY(QVariantList columns READ columns CONSTANT FINAL)               // {text, chars}
    Q_PROPERTY(int sort READ sort NOTIFY changed FINAL)
    Q_PROPERTY(bool down READ down NOTIFY changed FINAL)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(QString chosen READ chosen NOTIFY changed FINAL)
    Q_PROPERTY(QString about READ about NOTIFY changed FINAL)    // all of the chosen one, to be read and copied
    Q_PROPERTY(QVariantList acts READ acts NOTIFY changed FINAL) // {op, text, why}; why it can't be, "" when it can
    Q_PROPERTY(State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL) // why there is nothing, or that it is not all
public:
    enum State
    {
        Loading,
        Filled,
        Empty,
        NoMatch,
        Failed
    };
    Q_ENUM(State)

    struct Column
    {
        QString text;
        int chars;
        bool number = false;
    };

    RowsModel* rows() { return &m_rows; }

    QVariantList columns() const;

    int sort() const { return m_sort; }

    bool down() const { return m_down; }

    QString search() const { return m_search; }

    void setSearch(const QString& text);

    QString chosen() const { return m_chosen; }

    virtual QString about() const = 0;
    virtual QVariantList acts() const = 0;
    State state() const;

    QString note() const { return m_note; }

    virtual void clear();                 // as before the first answer
    void setDoing(const QString& whyNot); // why nothing can be done at all: only looking, or something runs already
    Q_INVOKABLE void sortBy(int column);
    Q_INVOKABLE void choose(const QString& key);

signals:
    void changed();

protected:
    // `sorted`: what each column is sorted by.
    struct Row
    {
        QString key;
        QStringList cells;
        QVariantList sorted;
        int tone = 1;
        QString also;
    }; // also: searched too

    ManageList(QList<Column> columns, int sort, bool down, QObject* parent);
    void fill(QList<Row> rows, const std::string& reason);
    virtual QString chosenWhyNot() const = 0; // of the chosen one alone
    QVariantMap act(const char* op, const QString& text, const QString& whyNot = {}) const;
    QString m_chosen;
    QString m_whyNot;

private:
    void show();
    QList<Column> m_columns;
    QList<Row> m_all;
    RowsModel m_rows;
    int m_sort;
    bool m_down;
    bool m_loaded = false;
    bool m_failed = false;
    QString m_search;
    QString m_note;
};

} // namespace updraft::fleet_ui
