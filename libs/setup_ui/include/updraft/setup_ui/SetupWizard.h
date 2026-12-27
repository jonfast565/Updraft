// +--------------------------------------------------------------------------------------------------+
// | File:        SetupWizard.h                                                                       |
// | Description: What the setup window shows and does for a SetupSession: the pages the script names |
// |              (or the usual ones), which of them is up, and what its buttons do.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/FinishPage.h"
#include "updraft/setup_ui/FolderPage.h"
#include "updraft/setup_ui/LicensePage.h"
#include "updraft/setup_ui/ProgressPage.h"
#include "updraft/setup_ui/ScriptPage.h"
#include "updraft/setup_ui/SectionChoice.h"
#include "updraft/setup_ui/SectionsPage.h"
#include "updraft/setup_ui/WelcomePage.h"

#include <QColor>
#include <QImage>

namespace updraft::setup_ui
{

// What the setup window shows and does for a SetupSession: the pages the script names (or the usual ones), which of
// them is up, and what its buttons do. The button of the page before the run starts it.
class UPDRAFT_SETUP_UI_EXPORT SetupWizard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SetupWindow")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QString product READ product CONSTANT FINAL)
    Q_PROPERTY(bool hasIcon READ hasIcon CONSTANT FINAL)     // the publisher's WizardIcon
    Q_PROPERTY(bool hasArt READ hasArt NOTIFY changed FINAL) // WizardImage, beside the first and the last page
    Q_PROPERTY(QQmlListProperty<updraft::setup_ui::SetupPage> pages READ list CONSTANT FINAL)
    Q_PROPERTY(int index READ index NOTIFY changed FINAL)
    Q_PROPERTY(QString heading READ heading NOTIFY changed FINAL)
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString verb READ verb NOTIFY changed FINAL)
    Q_PROPERTY(bool canNext READ canNext NOTIFY changed FINAL)
    Q_PROPERTY(QString why READ why NOTIFY changed FINAL) // it can't
    Q_PROPERTY(bool canBack READ canBack NOTIFY changed FINAL)
    Q_PROPERTY(bool canCancel READ canCancel NOTIFY changed FINAL)
    Q_PROPERTY(bool running READ running NOTIFY changed FINAL)
    Q_PROPERTY(bool finished READ finished NOTIFY changed FINAL)
    Q_PROPERTY(bool asking READ asking NOTIFY changed FINAL) // whether to stop the run
    Q_PROPERTY(QString stopQuestion READ stopQuestion CONSTANT FINAL)
    Q_PROPERTY(updraft::setup_ui::ActivityLog* log READ log CONSTANT FINAL)
    Q_PROPERTY(updraft::setup_ui::SetupQuestion* question READ question CONSTANT FINAL)
public:
    SetupWizard(setup::SetupSession& session, Mode mode, QObject* parent = nullptr);
    ~SetupWizard() override;

    QString title() const { return m_title; }

    void setTitle(const QString& title);

    QString product() const { return m_says.product(); }

    bool hasIcon() const { return !m_icon.isNull(); }

    bool hasArt() const;

    const QImage& icon() const { return m_icon; }

    const QImage& art() const { return m_art; }

    QColor accent() const; // WizardColor; invalid when there is none

    int index() const { return m_index; }

    SetupPage* page() const { return m_pages.at(m_index); }

    template <class Page>
    Page* current() const
    {
        return qobject_cast<Page*>(page());
    }

    QString heading() const { return page()->title(); }

    QString words() const { return page()->words(); }

    QString verb() const;
    bool canNext() const;

    QString why() const { return page()->why(); }

    bool canBack() const;

    bool canCancel() const { return !finished() && !m_run.stopping(); }

    bool running() const { return m_run.running(); }

    bool finished() const { return m_run.finished(); }

    bool asking() const { return m_asking; }

    QString stopQuestion() const { return m_says.stopQuestion(); }

    const uds::RunResult& result() const { return m_run.result(); }

    SetupRun* run() { return &m_run; }

    ActivityLog* log() { return &m_log; }

    SetupQuestion* question() { return m_run.question(); }

    QQmlListProperty<SetupPage> list() { return { this, &m_pages }; }

    Q_INVOKABLE void next();
    Q_INVOKABLE void back();
    Q_INVOKABLE void cancel(); // closes the window; while it runs, asks
    Q_INVOKABLE void stop();
    Q_INVOKABLE void goOn();
    Q_INVOKABLE bool mayClose();

    Q_INVOKABLE void look() { page()->look(); }

    std::function<QString(const QString& from)> pickFolder; // these ask the system; a test answers itself
    std::function<void(const QUrl&)> openUrl;

signals:
    void changed();
    void closeWanted();

private:
    QStringList order() const;
    void addPages();
    void add(SetupPage* page);
    void go(int index);
    void ended(bool ok);

    bool before(SetupPage::Kind kind) const
    {
        return m_index + 1 < m_pages.size() && m_pages[m_index + 1]->kind() == kind;
    }

    setup::SetupSession& m_session;
    SetupWords m_says;
    QString m_title;
    QImage m_icon;
    QImage m_art;
    ActivityLog m_log;
    SetupRun m_run; // after what it reports to
    QList<SetupPage*> m_pages;
    int m_index = 0;
    bool m_asking = false;
};

} // namespace updraft::setup_ui
