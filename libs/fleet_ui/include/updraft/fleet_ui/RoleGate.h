#pragma once
#include "updraft/fleet_client/Session.h"
#include "updraft/fleet_ui/Export.h"

#include <QHash>
#include <QObject>
#include <QPushButton>
#include <QWidget>
#include <optional>

namespace updraft::fleet_ui {

// Keeps controls a role can't use disabled, and says why on them. It is a courtesy: the server refuses the request
// whatever the console shows. The pages go on enabling and disabling their own controls; this only holds back.
class UPDRAFT_FLEET_UI_EXPORT RoleGate : public QObject {
    Q_OBJECT
public:
    explicit RoleGate(QObject *parent = nullptr) : QObject(parent) {}
    void add(QWidget *control, const char *role);                                    // "operator", "admin"
    void cover(QWidget *page, const char *role, const QList<QWidget *> &except = {});   // every push button on it now
    void setSession(const std::optional<fleet_client::Session> &session);            // nullopt: not known yet, nothing is held back
    bool may(const char *role) const { return !m_session || m_session->may(role); }
    QString why(const char *role) const;

protected:
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Held { const char *role; bool wanted; bool held; QString toolTip; };
    void apply(QWidget *w, Held &h);
    QHash<QObject *, Held> m_controls;
    std::optional<fleet_client::Session> m_session;
};

} // namespace updraft::fleet_ui
