#pragma once
#include "updraft/ui_style/EmptyState.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/JobsView.h"

#include <QComboBox>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QStackedLayout>
#include <QWidget>

namespace updraft::fleet_ui {

// The scripts and jobs the console's signed commands ran: across the fleet, or for one machine, each with its script text
// and output. The text is the server's copy unless this console signed it itself; the page says which.
class UPDRAFT_FLEET_UI_EXPORT ScriptsPage : public QWidget {
    Q_OBJECT
public:
    explicit ScriptsPage(QWidget *parent = nullptr);
    void setMachines(const QJsonArray &machines);   // fills the filter and the names the table shows
    void showMachine(const QString &id);            // "" = every machine
    QString machine() const;

    JobsView *view() const { return m_view; }
    QComboBox *machineFilter() const { return m_machine; }
    ui_style::EmptyState *empty() const { return m_empty; }
    QLabel *summary() const { return m_summary; }
    QPushButton *newButton() const { return m_new; }

signals:
    void machineFilterChanged(const QString &machine);
    void editorRequested();   // "New script…"

private:
    void showEmptyOrView();
    JobsView *m_view;
    QComboBox *m_machine;
    QLabel *m_summary;
    QPushButton *m_new;
    ui_style::EmptyState *m_empty;
    QStackedLayout *m_stack;
};

} // namespace updraft::fleet_ui
