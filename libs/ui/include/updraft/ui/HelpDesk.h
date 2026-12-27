// +--------------------------------------------------------------------------------------------------+
// | File:        HelpDesk.h                                                                          |
// | Description: Asking whoever looks after this computer for help, and what became of it.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/ui/Export.h"
#include "updraft/ui/PortalLink.h"

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// Asking whoever looks after this computer for help, and what became of it. The agent keeps the requests; only one's
// own are here.
class UPDRAFT_UI_EXPORT HelpDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AgentDesk")
    Q_PROPERTY(bool offered READ offered NOTIFY changed FINAL)
    Q_PROPERTY(
        QVariantList requests READ requests NOTIFY changed FINAL) // [{title, line, note, tone}], the newest first
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)   // nothing can be asked now
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)     // who reads it
    // the form
    Q_PROPERTY(QStringList subjects READ subjects CONSTANT FINAL)
    Q_PROPERTY(int subject READ subject WRITE setSubject NOTIFY changed FINAL) // -1 = none chosen yet
    Q_PROPERTY(QString note READ note WRITE setNote NOTIFY changed FINAL)
    Q_PROPERTY(QString noteProblem READ noteProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString room READ room NOTIFY changed FINAL) // how much more fits, near the end
    Q_PROPERTY(bool attach READ attach WRITE setAttach NOTIFY changed FINAL)
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed FINAL) // exactly what goes along
    Q_PROPERTY(QString whyNotSend READ whyNotSend NOTIFY changed FINAL)
    Q_PROPERTY(QString refused READ refused NOTIFY changed FINAL)
public:
    explicit HelpDesk(PortalLink* link, QObject* parent = nullptr);

    bool offered() const { return m_offered; }

    QVariantList requests() const;
    QString whyNot() const;
    QString words() const;
    static QStringList subjects();

    int subject() const { return m_subject; }

    void setSubject(int i);

    QString note() const { return m_note; }

    void setNote(const QString& text);
    QString noteProblem() const;
    QString room() const;

    bool attach() const { return m_attach; }

    void setAttach(bool on);
    QStringList problems() const;
    QString whyNotSend() const;

    QString refused() const { return m_refused; }

    Q_INVOKABLE void begin(); // the form, from the start
    Q_INVOKABLE void send();

signals:
    void changed();
    void asked(); // show the form
    void sent();  // put it away

private:
    static QString q(const base::Json& j);
    static QString moment(const base::Json& iso);

    void connected();
    void load();
    void showProblems();
    static int subjectAt(const std::string& code);
    static QString reasonText(const QString& code);
    PortalLink* m_link;
    base::Json m_all;
    base::Json m_problems;
    QString m_note;
    QString m_refused;
    int m_subject = -1;
    bool m_offered = false;
    bool m_online = false;
    bool m_attach = false;
    bool m_sending = false;
};

} // namespace updraft::ui
