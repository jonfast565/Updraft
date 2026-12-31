// +--------------------------------------------------------------------------------------------------+
// | File:        HelpBoard.h                                                                         |
// | Description: Who asked for help at a machine, on the Overview: what about, since when, and who   |
// |              has taken it.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/console_core/FleetSettings.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/model/HelpRequest.h"

#include <QObject>

namespace updraft::fleet_ui
{

class ConsoleCore;

// Who asked for help at a machine, on the Overview: what about, since when, and who has taken it. An answer is an
// approved message.
class UPDRAFT_FLEET_UI_EXPORT HelpBoard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // text, line, tone, fresh
    Q_PROPERTY(bool shown READ shown NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)     // why nothing can be read
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // it can't be taken or closed here
    // the one that is open
    Q_PROPERTY(QString heading READ heading NOTIFY changed FINAL)
    Q_PROPERTY(QString since READ since NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL) // what was written
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed FINAL)
    Q_PROPERTY(bool fresh READ fresh NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotAnswer READ whyNotAnswer NOTIFY changed FINAL)
    Q_PROPERTY(bool forRights READ forRights NOTIFY changed FINAL) // it asks to be an administrator there for a time
    Q_PROPERTY(QString whyNotAllow READ whyNotAllow NOTIFY changed FINAL)
public:
    explicit HelpBoard(ConsoleCore* core, QObject* parent = nullptr);

    RowsModel* rows() { return &m_rows; }

    bool shown() const { return m_rows.count() > 0 || !m_problem.isEmpty(); }

    QString title() const
    {
        return m_rows.count() > 0 ? tr("Help requests: %1").arg(m_rows.count()) : tr("Help requests");
    }

    QString note() const { return m_problem; }

    QString whyNot() const;
    QString heading() const;
    QString since() const;
    QString words() const;
    QStringList problems() const;

    bool forRights() const { return one()["request"]["subject"].asString() == HelpRequest::kRights; }

    QString whyNotAllow() const;

    bool fresh() const { return one()["state"].asString() == "sent"; }

    QString whyNotAnswer() const;

    Q_INVOKABLE void open(const QString& key);
    Q_INVOKABLE void take(const QString& key); // "" = the one that is open
    Q_INVOKABLE void close();                  // that one
    Q_INVOKABLE void answer();
    Q_INVOKABLE void allow(); // its form comes next
    Q_INVOKABLE void showMachine();
    void empty();
    void fetch();

signals:
    void changed();
    void opened();
    void gone(); // the open one was closed, here or elsewhere
    void answerWanted(const QString& machine, const QString& title);
    void machineWanted(const QString& machine);
    void allowed(); // the form is open

private:
    static QString q(const std::string& s);
    static QString moment(const base::Json& iso);

    const base::Json& one() const;
    void put(const base::Json& answer);
    void send(const QString& key, const char* state);
    QString nameOf(const std::string& machine) const;
    QString whyNotThere(fleet::CommandAction action, std::initializer_list<const char*> settings) const;
    static QString subjectOf(const base::Json& request);
    ConsoleCore* m_core;
    base::Json m_all; // the server's "requests"
    RowsModel m_rows;
    FleetSettings m_settings; // of the open one's machine: whether it takes a message
    LiveTimer m_timer;
    QString m_open;
    QString m_problem;
};

} // namespace updraft::fleet_ui
