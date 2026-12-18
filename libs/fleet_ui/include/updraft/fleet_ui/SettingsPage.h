#pragma once
#include "updraft/fleet_ui/Export.h"
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QWidget>

namespace updraft::fleet_ui {

// Where the fleet server is and the admin token to use with it.
class UPDRAFT_FLEET_UI_EXPORT SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(QWidget *parent = nullptr);
    void setServer(const QUrl &url, const QString &token);
    void showResult(const QString &error);   // "" = connected
    QLineEdit *urlEdit() const { return m_url; }
    QLineEdit *tokenEdit() const { return m_token; }
    QPushButton *connectButton() const { return m_connect; }
    void addSection(const QString &title, QWidget *content);   // a titled card under the server form

signals:
    void connectRequested(const QUrl &url, const QByteArray &token);

private:
    QLineEdit *m_url, *m_token;
    QPushButton *m_connect;
    QLabel *m_result;
};

} // namespace updraft::fleet_ui
