#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/QtAgentClient.h"

#include <QDialog>
#include <QLabel>

namespace updraft::ui {

// The agent's facts about this computer, as they are while the window is open.
class UPDRAFT_UI_EXPORT AboutComputer : public QDialog {
    Q_OBJECT
public:
    explicit AboutComputer(QtAgentClient *agent, QWidget *parent = nullptr);
    QLabel *policy() const { return m_policy; }

private:
    void refresh();
    QtAgentClient *m_agent;
    QLabel *m_machine, *m_platform, *m_policy, *m_lastCheck, *m_updates;
};

} // namespace updraft::ui
