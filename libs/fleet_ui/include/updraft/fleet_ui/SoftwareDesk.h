#pragma once
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/RowsModel.h"
#include "updraft/fleet_ui/SoftwarePage.h"

namespace updraft::fleet_ui {

// The products the machines report: which one is chosen, how its versions are spread over the fleet, and bringing the
// machines behind up to date.
class UPDRAFT_FLEET_UI_EXPORT SoftwareDesk : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by ConsoleDesk")
    Q_PROPERTY(updraft::fleet_ui::RowsModel *list READ list CONSTANT FINAL)           // text, line, tone
    Q_PROPERTY(updraft::fleet_ui::RowsModel *versions READ versions CONSTANT FINAL)   // version, machines, share (of 1), note
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString line READ line NOTIFY changed FINAL)
    Q_PROPERTY(QString vendor READ vendor NOTIFY changed FINAL)                       // the vendor's own installer puts it there
    Q_PROPERTY(int state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)                         // in place of the products
    Q_PROPERTY(QString words READ words NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)                       // the role doesn't allow sending
public:
    enum State { Shown, Loading, Empty, Failed };
    Q_ENUM(State)
    explicit SoftwareDesk(ConsoleCore *core, QObject *parent = nullptr);
    void empty();                                                                     // somebody else signs in

    RowsModel *list() { return &m_list; }
    RowsModel *versions() { return &m_versions; }
    QString chosen() const { return m_chosen; }
    void choose(const QString &product);
    QString line() const { return lineOf(product()); }
    QString vendor() const;
    int state() const;
    QString title() const;
    QString words() const;
    QString whyNot() const;
    Q_INVOKABLE void push();                                                          // the newest version, when somebody is behind

    static QString lineOf(const SoftwarePage::Product &p);

signals:
    void changed();

private:
    void refresh();
    void show();
    SoftwarePage::Product product() const;
    ConsoleCore *m_core;
    QList<SoftwarePage::Product> m_products;
    RowsModel m_list, m_versions;
    QString m_chosen;
    bool m_got = false;
};

} // namespace updraft::fleet_ui
