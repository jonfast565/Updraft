// +--------------------------------------------------------------------------------------------------+
// | File:        KeepUpdatedDesk.h                                                                   |
// | Description: Asks once whether Updraft may keep itself up to date, on a computer whose agent is  |
// |              installed and goes by nothing yet.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/ui/AgentHelper.h"
#include "updraft/ui/Export.h"

#include <QObject>
#include <QSettings>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <string>

namespace updraft::ui
{

// Asks once whether Updraft may keep itself up to date, on a computer whose agent is installed and goes by nothing yet.
// Later it is in the settings. updraftd does it; the token is passed on and never kept here.
class UPDRAFT_UI_EXPORT KeepUpdatedDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(bool offered READ offered NOTIFY changed FINAL)       // it can be turned on here
    Q_PROPERTY(bool needsToken READ needsToken NOTIFY changed FINAL) // the repository is private
    Q_PROPERTY(QString token READ token WRITE setToken NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
    Q_PROPERTY(bool asksFirst READ asksFirst NOTIFY changed FINAL) // an administrator is asked for
public:
    using Look = std::function<base::Json(const std::string& program, bool own)>; // may take a while
    explicit KeepUpdatedDesk(QObject* parent = nullptr);

    void setRun(AgentHelper::Run run) { m_run = std::move(run); } // tests

    void setLook(Look look) { m_look = std::move(look); } // tests

    void setProgram(const std::string& program) { m_program = program; } // tests

    // Whether an agent answers already.
    void setAnswers(std::function<bool()> answers) { m_answers = std::move(answers); }

    // `settings`: remembers that the person was asked.
    void start(std::unique_ptr<QSettings> settings, int afterMs = 8000);

    bool offered() const { return m_offered && !(m_answers && m_answers()); }

    bool needsToken() const { return m_needsToken; }

    QString token() const { return m_token; }

    void setToken(const QString& token);
    QString whyNot() const;

    QString refused() const { return m_refused; }

    bool asksFirst() const { return !AgentHelper::isOwn(m_program); }

    Q_INVOKABLE void begin();
    Q_INVOKABLE void turnOn();
    Q_INVOKABLE void leave(); // not now: it isn't asked by itself again

signals:
    void changed();
    void asked();   // the sheet opens
    void asksNow(); // by itself: the window has to be there
    void turnedOn();

private:
    static base::Json ask(const std::string& program, bool own);

    void look();
    void looked(const base::Json& said);
    void answered(const AgentHelper::Result& result);
    void remember();

    AgentHelper::Run m_run = &AgentHelper::run;
    Look m_look = &ask;
    std::function<bool()> m_answers;
    std::unique_ptr<QSettings> m_settings;
    std::string m_program;
    QTimer m_wait;
    QString m_token;
    QString m_refused;
    bool m_offered = false;
    bool m_needsToken = true;
    bool m_busy = false;
};

} // namespace updraft::ui
