// +--------------------------------------------------------------------------------------------------+
// | File:        SureDesk.h                                                                          |
// | Description: Yes or no before something is given up.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/fleet_forms/SureQuestion.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// Yes or no before something is given up.
class UPDRAFT_SESSION_UI_EXPORT SureDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(QString title READ title NOTIFY asked FINAL)
    Q_PROPERTY(QString words READ words NOTIFY asked FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY asked FINAL)
public:
    using QObject::QObject;
    int ask(const SureQuestion& question, std::function<void()> yes); // its number, for takeBack()

    QString title() const { return m_question.title; }

    QString words() const { return m_question.words; }

    QString verb() const { return m_question.verb; }

    Q_INVOKABLE void yes();

    Q_INVOKABLE void close() { m_yes = {}; }

    void takeBack(int number); // when there is nothing left to ask about; another question stays

signals:
    void asked();
    void takenBack();

private:
    SureQuestion m_question;
    std::function<void()> m_yes;
    int m_number = 0;
};

} // namespace updraft::fleet_ui
