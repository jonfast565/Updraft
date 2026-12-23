#pragma once
#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui/WorkPanel.h"
#include "updraft/ui/Export.h"

#include <QFrame>
#include <QLabel>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>

class QTabWidget;
class QTextBrowser;

namespace updraft::ui {

// Main window: a header (brand, machine, connection chip), a call-out banner for agent problems, and tabs:
// Software (actions, products table with status badges and per-row progress, a live progress card, a collapsible
// details log), History, Activity (each install/update/rollback) and Agent (machine facts).
class UPDRAFT_UI_EXPORT MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QtAgentClient *agent, QWidget *parent = nullptr);

    // Test hooks (the widgets are otherwise private).
    QTableWidget *productsTable() const { return m_products; }
    QProgressBar *progressBar() const { return m_bar; }
    QLabel *banner() const { return m_banner; }
    QLabel *progressLabel() const { return m_progressLabel; }
    QTableWidget *historyTable() const { return m_history; }
    QPushButton *cancelButton() const { return m_cancel; }
    QPushButton *pauseWorkButton() const { return m_pauseWork; }     // on the progress card, for the running install
    QPushButton *resumeWorkButton() const { return m_resumeWork; }
    WorkPanel *workPanel() const { return m_workPanel; }
    QProgressBar *phaseBar() const { return m_phaseBar; }
    QLabel *timeLabel() const { return m_timeLabel; }
    QTableWidget *jobsTable() const { return m_jobs; }
    QFrame *whatsNewCard() const { return m_whatsNew; }
    QTextBrowser *notesView() const { return m_notes; }
    QPushButton *installNowButton() const { return m_installNow; }
    QPushButton *tonightButton() const { return m_tonight; }
    QPushButton *installAtButton() const { return m_installAt; }
    QPushButton *skipButton() const { return m_skip; }
    // Links in release notes open here (tests replace it); only http(s) and mailto links are followed.
    std::function<void(const QUrl &)> openLink;

    // Overridable so tests (and headless runs) don't block on modal dialogs.
    std::function<QString(const QString &title, const QString &label, const QStringList &items, const QString &current)> pickVersion;
    // "Install at…": returns the chosen moment, or an invalid time when cancelled. `suggested` is where the picker starts.
    std::function<QDateTime(const QString &title, const QDateTime &suggested)> pickTime;

    static QString friendlyAt(const QDateTime &at);
    static QString openApplication(const QJsonObject &pending);   // the name of the one an update waits for

protected:
    void changeEvent(QEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;

private slots:
    void refreshProducts();
    void refreshProgress();
    void refreshHistory();
    void refreshJobs();
    void refreshRowBars();
    void tick();
    void refreshConnection();
    void refreshWorkButtons();

private:
    QString selectedProduct() const;
    void onUpdate();
    void onRollback();
    void onChannel();
    void applyStyle();
    void showBanner(const QString &text, int tone);
    void refreshDetails();
    void refreshWhatsNew();
    QJsonObject pendingRelease(QString *product) const;

    QtAgentClient *m_agent;
    QLabel *m_banner, *m_bannerIcon, *m_progressLabel, *m_info, *m_timeLabel, *m_subtitle, *m_chip;
    QLabel *m_machine, *m_platform, *m_serial, *m_lastCheck, *m_updates;
    QFrame *m_bannerFrame, *m_progressCard, *m_chipFrame;
    QWidget *m_facts, *m_empty;
    QProgressBar *m_bar, *m_phaseBar;
    QTimer m_tick;
    QPushButton *m_pauseWork, *m_resumeWork;
    WorkPanel *m_workPanel;
    QString m_notice;            // the agent's last answer to stop/pause/resume, shown while nothing more urgent is
    int m_noticeTone = 0;
    QPushButton *m_cancel, *m_update, *m_rollback, *m_channel, *m_check, *m_pause;
    QToolButton *m_detailsToggle;
    QTableWidget *m_products, *m_history, *m_jobs;
    QTabWidget *m_tabs;
    QPlainTextEdit *m_details;
    QFrame *m_whatsNew;
    QLabel *m_whatsNewTitle, *m_whatsNewInfo;
    QTextBrowser *m_notes;
    QPushButton *m_installNow, *m_tonight, *m_installAt, *m_skip;
    int m_bannerTone = 0;
    int m_chipTone = 0;
    bool m_styling = false;
};

} // namespace updraft::ui
