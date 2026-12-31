// +--------------------------------------------------------------------------------------------------+
// | File:        RootKeyForm.h                                                                       |
// | Description: Asks for the main key for one change to the trust file, with what will be approved  |
// |              in plain words, and for the fingerprint of a key that nothing proves: it is typed   |
// |              as its owner reads it out, and shown only once that fits.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/people_ui/Export.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/fleet_forms/ApproverChange.h"

#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

// Asks for the main key for one change to the trust file, with what will be approved in plain words, and for the
// fingerprint of a key that nothing proves: it is typed as its owner reads it out, and shown only once that fits. The
// key is held only while it is handed to whoever asked, unless a person chooses to keep it in this computer's key
// store.
class UPDRAFT_PEOPLE_UI_EXPORT RootKeyForm : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ApproversDesk")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY changed FINAL)
    Q_PROPERTY(QString warning READ warning NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(bool lossy READ lossy NOTIFY changed FINAL)
    Q_PROPERTY(bool saved READ saved NOTIFY changed FINAL) // in this computer's key store
    Q_PROPERTY(QString file READ file NOTIFY changed FINAL)
    Q_PROPERTY(QStringList recent READ recent NOTIFY asked FINAL) // files used before
    Q_PROPERTY(bool mayKeep READ mayKeep NOTIFY changed FINAL)
    Q_PROPERTY(bool keep READ keep WRITE setKeep NOTIFY changed FINAL)
    Q_PROPERTY(bool lasting READ lasting NOTIFY changed FINAL) // how long the certificate lasts can be chosen
    Q_PROPERTY(bool shorter READ shorter WRITE setShorter NOTIFY changed FINAL)
    Q_PROPERTY(bool asksPrint READ asksPrint NOTIFY changed FINAL)
    Q_PROPERTY(QString print READ print WRITE setPrint NOTIFY changed FINAL) // as read out
    Q_PROPERTY(QString printProblem READ printProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString wholePrint READ wholePrint NOTIFY changed FINAL) // "" until it fits: to compare the rest
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
public:
    using Answer = std::function<void(const std::string& rootSecret)>;
    using Pick = std::function<QString()>; // the file a person chose, or ""
    explicit RootKeyForm(QObject* parent = nullptr);

    void setPick(Pick pick) { m_pick = std::move(pick); }

    void ask(const ApproverChange& what, Answer answer); // `answer` runs once, only for yes

    QString title() const { return m_what.title; }

    QString summary() const { return m_what.summary; }

    QString warning() const { return m_what.warning; }

    QString verb() const { return m_what.verb; }

    bool lossy() const { return m_what.lossy; }

    bool saved() const;

    QString file() const { return m_file; }

    QStringList recent() const;
    bool mayKeep() const;

    bool keep() const { return m_keep; }

    void setKeep(bool on)
    {
        m_keep = on;
        emit changed();
    }

    bool lasting() const { return bool(m_what.lasting); }

    bool shorter() const { return m_what.shorter; }

    void setShorter(bool on)
    {
        m_what.shorter = on;
        emit changed();
    }

    bool asksPrint() const { return !m_what.readOut.empty(); }

    QString print() const { return m_print; }

    void setPrint(const QString& text)
    {
        m_print = text;
        emit changed();
    }

    QString printProblem() const;
    QString wholePrint() const;
    QString whyNot() const;

    QString problem() const { return m_problem; }

    Q_INVOKABLE void choose();
    Q_INVOKABLE void use(const QString& file);
    Q_INVOKABLE void forget(); // the saved one
    Q_INVOKABLE void approve();
    Q_INVOKABLE void close(); // without

signals:
    void changed();
    void asked();
    void finished();
    void ringChanged(); // the main key is kept here now, or no longer

private:
    static std::string rootKeyId();

    std::string load(std::string* why) const;
    void say(const QString& problem);

    bool fits() const { return !asksPrint() || says() == certs::ReadOut::Says::Same; }

    certs::ReadOut::Says says() const { return certs::ReadOut::compare(m_print.toStdString(), m_what.readOut); }

    ApproverChange m_what;
    Answer m_answer;
    Pick m_pick;
    QString m_file;
    QString m_problem;
    QString m_print;
    bool m_keep = false;
};

} // namespace updraft::fleet_ui
