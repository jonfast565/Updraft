#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/HistoryView.h"
#include "updraft/ui/JobLog.h"
#include "updraft/ui/ProductView.h"
#include "updraft/ui/QtAgentClient.h"
#include "updraft/ui/WhatsNewCard.h"
#include "updraft/ui/WorkPanel.h"
#include "updraft/ui_style/Banner.h"

#include <QAction>
#include <QDateTime>
#include <QHash>
#include <QMainWindow>
#include <QMenu>
#include <QTimer>

class QHBoxLayout;
class QToolButton;

namespace updraft::ui {

// The agent's window. Updates: the products, what is new in the selected one, and the work under way. History: what
// happened. The facts about this computer and the notification settings are in the menu.
class UPDRAFT_UI_EXPORT MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QtAgentClient *agent, QWidget *parent = nullptr);

    // Test hooks (the widgets are otherwise private).
    ui_style::Views *views() const { return m_views; }
    QTableWidget *productsTable() const { return m_products; }
    ui_style::ListStates *productStates() const { return m_states; }
    ui_style::Banner *banner() const { return m_banner; }
    ui_style::Badge *badge() const { return m_badge; }
    WhatsNewCard *whatsNew() const { return m_whatsNew; }
    WorkPanel *workPanel() const { return m_work; }
    JobLog *log() const { return m_log; }
    HistoryView *history() const { return m_history; }
    QLabel *hint() const { return m_hint; }
    QPushButton *updateButton() const { return m_update; }
    QPushButton *rollBackButton() const { return m_rollBack; }
    QPushButton *channelButton() const { return m_channel; }
    QPushButton *checkButton() const { return m_check; }
    QPushButton *pauseButton() const { return m_pause; }
    QMenu *moreMenu() { return &m_more; }

    // Overridable so tests do not block on modal dialogs. pickTime: an invalid time, pickChannel: "" when cancelled.
    std::function<bool(const QString &question, const QString &consequence, const QString &verb)> confirm;
    std::function<QDateTime(const QString &what, const QDateTime &suggested)> pickTime;
    std::function<QString(const QString &product, const QString &current)> pickChannel;

    void selectProduct(const QString &name);
    static QString friendlyAt(const QDateTime &at);
    // "The channel was not changed: …", for a request the agent refused.
    static QString failureText(const QString &method, const QString &error);

signals:
    void notificationsRequested();
    void quitRequested();
    void closed();

protected:
    void changeEvent(QEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;
    void closeEvent(QCloseEvent *e) override;

private:
    static constexpr int kStatusCol = 3;   // of the products table
    QHBoxLayout *makeHeader();
    QWidget *makeUpdates();
    QHBoxLayout *makeActions();
    void makeMenus();
    void connectAgent();
    void connectActions();
    void connectCard();
    void setDialogs();
    void applyStyle();
    ProductView selected() const;
    ProductView::Status statusOf(const ProductView &p) const;
    void refreshAll();
    void refreshStatus();
    void refreshBadge();
    void refreshProducts();
    void refreshStatuses();
    void refreshActions();
    void refreshProgress();
    void setProductRow(int row, const ProductView &p);
    void tell(const QString &key, const QString &text, ui_style::Tone tone);
    void asked();          // a click went to the agent: its buttons wait for the answer
    void answered();
    void approveAt();
    void approve(const QString &when);

    QtAgentClient *m_agent;
    ui_style::Banner *m_banner;
    ui_style::Badge *m_badge;
    QLabel *m_subtitle, *m_hint;
    QPushButton *m_check, *m_pause, *m_update, *m_rollBack, *m_channel;
    QToolButton *m_moreButton;
    QMenu m_more;
    QAction *m_about, *m_notifications;
    ui_style::Views *m_views;
    QTableWidget *m_products;
    ui_style::ListStates *m_states;
    WhatsNewCard *m_whatsNew;
    WorkPanel *m_work;
    JobLog *m_log;
    HistoryView *m_history;
    QHash<QString, QString> m_told;   // what the banner was last given, by key: a dismissed message stays dismissed
    QTimer m_waiting;                 // running while the agent has not answered yet
};

} // namespace updraft::ui
