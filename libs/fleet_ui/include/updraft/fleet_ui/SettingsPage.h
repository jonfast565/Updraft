#pragma once
#include "updraft/fleet_ui/Export.h"
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace updraft::fleet_ui {

// Which fleet server this is connected to. Signing in, to this one or another, is a window of its own (SignInDialog).
class UPDRAFT_FLEET_UI_EXPORT SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);
    void setServer(const QUrl &url);
    void showResult(const QString &error);   // "" = connected
    QLabel *server() const { return m_server; }
    QPushButton *signInButton() const { return m_signIn; }
    void addSection(const QString &title, QWidget *content);   // a titled card under the server form

signals:
    void signInRequested();

private:
    QPushButton *m_signIn;
    QLabel *m_server, *m_result;
    QVBoxLayout *m_sections;
};

} // namespace updraft::fleet_ui
