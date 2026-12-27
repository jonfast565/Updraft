// +--------------------------------------------------------------------------------------------------+
// | File:        NeedRow.h                                                                           |
// | Description: One thing a computer needs, as a line of the form: a system, a size, a runtime or a |
// |              program.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ide_ui/Export.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::ide_ui
{

// One thing a computer needs, as a line of the form: a system, a size, a runtime or a program. NeedsForm fills and
// judges it.
class UPDRAFT_IDE_UI_EXPORT NeedRow : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by NeedsForm")
    Q_PROPERTY(QString id READ id CONSTANT FINAL)
    Q_PROPERTY(int index READ index NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString example READ example CONSTANT FINAL)      // what an empty field means
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed FINAL) // of a system: it runs there
    Q_PROPERTY(bool named READ named CONSTANT FINAL)             // its name is typed, too
    Q_PROPERTY(bool measured READ measured CONSTANT FINAL)       // there is a "least" for it
    Q_PROPERTY(bool editable READ editable NOTIFY changed FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString least READ least WRITE setLeast NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString leastProblem READ leastProblem NOTIFY changed FINAL)
public:
    struct Kind
    {
        QString id;
        QString title;
        QString example;
        bool named = false;
        bool measured = true;
    };

    NeedRow(Kind kind, QObject* parent)
        : QObject(parent),
          m_kind(std::move(kind))
    {}

    void fill(int index, bool on, const QString& name, const QString& least,
              bool editable = true);                       // from the script; what is typed with a problem stays
    void judge(const QString& name, const QString& least); // what is wrong with each
    Q_INVOKABLE void revert();

    QString id() const { return m_kind.id; }

    QString title() const { return m_kind.title; }

    QString example() const { return m_kind.example; }

    int index() const { return m_index; } // of its Requires line; -1 without one

    bool on() const { return m_on; }

    void setOn(bool on);

    bool named() const { return m_kind.named; }

    bool measured() const { return m_kind.measured; }

    bool editable() const { return m_editable; }

    QString name() const { return m_name; }

    void setName(const QString& t);

    QString least() const { return m_least; }

    void setLeast(const QString& t);

    QString nameProblem() const { return m_nameProblem; }

    QString leastProblem() const { return m_leastProblem; }

    bool wrong() const { return !m_nameProblem.isEmpty() || !m_leastProblem.isEmpty(); }

    Q_INVOKABLE void leave()
    {
        if (!wrong())
        {
            emit left();
        }
    } // what was typed goes into the script

    Q_INVOKABLE void remove() { emit removed(); }

signals:
    void changed();
    void typed();
    void left();
    void removed();

private:
    Kind m_kind;
    int m_index = -1;
    bool m_on = false;
    bool m_editable = true;
    QString m_name;
    QString m_least;
    QString m_wasName;
    QString m_wasLeast;
    QString m_nameProblem;
    QString m_leastProblem;
};

} // namespace updraft::ide_ui
