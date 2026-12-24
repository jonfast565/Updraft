#pragma once
#include "updraft/fleet_ui/Export.h"
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace updraft::fleet_ui {

// Where the fleet server is, and signing in to it; or the shared admin token, the way from before accounts.
class UPDRAFT_FLEET_UI_EXPORT SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);
    void setServer(const QUrl &url, const QString &token);
    void showResult(const QString &error);   // "" = connected
    QLineEdit *urlEdit() const { return m_url; }
    QLineEdit *tokenEdit() const { return m_token; }
    QPushButton *connectButton() const { return m_connect; }
    QPushButton *signInButton() const { return m_signIn; }
    void addSection(const QString &title, QWidget *content);   // a titled card under the server form

signals:
    void connectRequested(const QUrl &url, const QByteArray &token);
    void signInRequested(const QUrl &url);

private:
    QComboBox *m_servers;     // the ones used before; its edit is m_url
    QLineEdit *m_url, *m_token;
    QPushButton *m_connect, *m_signIn;
    QLabel *m_result;
    QVBoxLayout *m_sections;
};

} // namespace updraft::fleet_ui
