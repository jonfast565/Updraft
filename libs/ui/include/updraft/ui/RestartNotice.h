#pragma once
#include "updraft/client/RestartClient.h"
#include "updraft/ui/Export.h"

#include <QDateTime>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

class QDialogButtonBox;

namespace updraft::ui {

// Tells the person at this machine that it will restart, and lets them put that off. It takes no focus when it appears.
class UPDRAFT_UI_EXPORT RestartNotice : public QDialog {
    Q_OBJECT
public:
    explicit RestartNotice(const client::RestartPlan &plan, QWidget *parent = nullptr);
    void setPlan(const client::RestartPlan &plan);
    void setProblem(const QString &text);   // why it could not be put off
    QLabel *headline() const { return m_headline; }
    QLabel *details() const { return m_details; }
    QPushButton *hourButton() const { return m_hour; }
    QPushButton *latestButton() const { return m_latest; }
    QPushButton *closeButton() const { return m_close; }

signals:
    void postponeRequested(int minutes);

protected:
    void changeEvent(QEvent *e) override;

private:
    void count();
    void fitText();
    static QDateTime local(base::TimePoint t);
    client::RestartPlan m_plan;
    QLabel *m_headline, *m_details, *m_countdown;
    QPushButton *m_hour, *m_latest;
    QDialogButtonBox *m_box;   // before its Close button
    QPushButton *m_close;
    QTimer m_timer;
};

} // namespace updraft::ui
