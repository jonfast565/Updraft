#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/ApprovalQuestion.h"
#include "updraft/packager_ui/KeyModel.h"

#include <QObject>

namespace updraft::fleet_ui
{

// The one question before a key approves something that is ready: what it is, what is lost by it, and which key. The answer
// goes to whoever asked, once.
class UPDRAFT_FLEET_UI_EXPORT ApproveDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)
    Q_PROPERTY(QString warning READ warning NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(bool lossy READ lossy NOTIFY changed FINAL)
    Q_PROPERTY(bool needReason READ needReason NOTIFY changed FINAL)
    Q_PROPERTY(bool byServer READ byServer NOTIFY changed FINAL) // no key is asked for
    Q_PROPERTY(
        QString withoutKey READ withoutKey NOTIFY changed FINAL) // said while there is no key, which is not needed
    Q_PROPERTY(bool understood READ understood WRITE setUnderstood NOTIFY changed FINAL)
    Q_PROPERTY(QString reason READ reason WRITE setReason NOTIFY changed FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel* key READ key CONSTANT FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    explicit ApproveDesk(QObject* parent = nullptr);
    void ask(const ApprovalQuestion& question,
             ApprovalQuestion::Answer answer); // while one is open, another is not asked: nothing is approved for it

    QString title() const { return m_question.title; }

    QString summary() const { return m_question.summary; }

    QString warning() const { return m_question.warning; }

    QString verb() const { return m_question.verb; }

    bool lossy() const { return m_question.lossy; }

    bool needReason() const { return m_question.needReason; }

    bool byServer() const { return m_question.byServer; }

    QString withoutKey() const { return m_key.ready() ? QString() : m_question.withoutKey; }

    bool understood() const { return m_understood; }

    void setUnderstood(bool on);

    QString reason() const { return m_reason; }

    void setReason(const QString& r);

    packager_ui::KeyModel* key() { return &m_key; }

    QString whyNot() const;

    QString problem() const { return m_problem; }

    Q_INVOKABLE void approve();
    Q_INVOKABLE void close(); // without approving

signals:
    void changed();
    void asked();
    void finished();

private:
    ApprovalQuestion m_question;
    ApprovalQuestion::Answer m_answer;
    packager_ui::KeyModel m_key;
    bool m_understood = false;
    QString m_reason, m_problem;
};

// Yes or no before something is given up.
class UPDRAFT_FLEET_UI_EXPORT SureDesk : public QObject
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
