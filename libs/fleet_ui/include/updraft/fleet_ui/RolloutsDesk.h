#pragma once
#include "updraft/fleet_ui/CommandsDesk.h"
#include "updraft/fleet_ui/ReviewDesk.h"
#include "updraft/fleet_ui/StagedDesk.h"

namespace updraft::fleet_ui {

// The Rollouts page: the staged rollouts, the commands sent, and those waiting for a second signature.
class UPDRAFT_FLEET_UI_EXPORT RolloutsDesk : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::fleet_ui::StagedDesk *staged READ staged CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::CommandsDesk *commands READ commands CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::ReviewDesk *review READ review CONSTANT FINAL)
    Q_PROPERTY(int view READ view WRITE setView NOTIFY viewChanged FINAL)
public:
    enum View { Staged, Commands, Waiting };
    Q_ENUM(View)
    explicit RolloutsDesk(ConsoleCore *core, QObject *parent = nullptr) : QObject(parent), m_staged(core), m_commands(core), m_review(core) {}
    StagedDesk *staged() { return &m_staged; }
    CommandsDesk *commands() { return &m_commands; }
    ReviewDesk *review() { return &m_review; }
    int view() const { return m_view; }
    void setView(int view)
    {
        if (view == m_view || view < Staged || view > Waiting) return;
        m_view = view;
        m_commands.setShown(m_shown && view == Commands);
        emit viewChanged();
    }
    void setShown(bool on)   // the page is on screen
    {
        m_shown = on;
        m_commands.setShown(on && m_view == Commands);
    }

signals:
    void viewChanged();

private:
    StagedDesk m_staged;
    CommandsDesk m_commands;
    ReviewDesk m_review;
    int m_view = Staged;
    bool m_shown = false;
};

} // namespace updraft::fleet_ui
