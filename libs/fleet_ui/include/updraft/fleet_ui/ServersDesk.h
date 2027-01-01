// +--------------------------------------------------------------------------------------------------+
// | File:        ServersDesk.h                                                                       |
// | Description: The list of fleet servers without its window: their names and addresses, whether    |
// |              each can be reached, and the form that adds or changes one.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/SignIn.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_forms/KnownServers.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/FoundServers.h"
#include "updraft/quick_style/RowsModel.h"

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <map>
#include <memory>

namespace updraft::fleet_ui
{

// The list of fleet servers without its window: their names and addresses, whether each can be reached, and the form
// that adds or changes one. It asks a server only what the sign-in asks, and only while somebody looks at the list.
class UPDRAFT_FLEET_UI_EXPORT ServersDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the console")
    Q_PROPERTY(updraft::quick_style::RowsModel* servers READ servers CONSTANT FINAL) // name, line, reach, tone
    Q_PROPERTY(QString chosen READ chosen WRITE choose NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotSignIn READ whyNotSignIn NOTIFY changed FINAL)
    Q_PROPERTY(QString whyNotRemove READ whyNotRemove NOTIFY changed FINAL)
    Q_PROPERTY(bool looking READ looking NOTIFY changed FINAL)        // for others on this network
    Q_PROPERTY(bool editing READ editing NOTIFY editingChanged FINAL) // the form is there instead of the list
    Q_PROPERTY(bool adding READ adding NOTIFY editingChanged FINAL)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QString address READ address WRITE setAddress NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString addressProblem READ addressProblem NOTIFY changed FINAL)
    Q_PROPERTY(bool canSave READ canSave NOTIFY changed FINAL)
public:
    explicit ServersDesk(QtFleetClient* client, QObject* parent = nullptr);

    FoundServers* nearby() { return &m_nearby; }

    bool looking() const { return m_nearby.looking(); }

    ~ServersDesk() override;

    quick_style::RowsModel* servers() { return &m_rows; }

    QString chosen() const { return m_chosen; }

    void choose(const QString& key);

    QString whyNotSignIn() const;
    QString whyNotRemove() const;

    bool editing() const { return m_editing; }

    bool adding() const { return m_was.isEmpty(); }

    QString name() const { return m_name; }

    void setName(const QString& name);

    QString address() const { return m_address; }

    void setAddress(const QString& address);
    QString nameProblem() const;
    QString addressProblem() const; // "" also while nothing was typed: canSave() says no

    bool canSave() const;

    Q_INVOKABLE void begin(); // and asks for the window
    Q_INVOKABLE void close(); // nobody looks any more
    Q_INVOKABLE void signIn();
    Q_INVOKABLE void add();
    Q_INVOKABLE void edit();
    Q_INVOKABLE void save();
    Q_INVOKABLE void back(); // from the form to the list
    Q_INVOKABLE void remove();

signals:
    void changed();
    void editingChanged();
    void wanted();
    void finished();
    void picked(const QUrl& server);
    void removed(const QUrl& server); // its kept sign-in is of no use any more

private:
    enum class Reach
    {
        Checking,
        Reached,
        NoFleet, // something answers there, but no fleet server
        Silent
    };

    struct Probe
    {
        std::unique_ptr<fleet_client::SignIn> line;
        Reach reach = Reach::Checking;
        bool asked = false; // and not answered yet
    };

    struct Said
    {
        QString text;
        int tone;
    };

    static Said words(Reach reach);
    QList<KnownServers::Server> all() const; // with those that run on this computer
    bool isCurrent(const QUrl& url) const;
    void ask(const QUrl& url);
    void askAll();
    void fill();
    void form(bool on, const QUrl& was);

    const FoundServers::Found* foundAt(const QUrl& url) const; // not on the list, but on this network

    QtFleetClient* m_client;
    FoundServers m_nearby;
    quick_style::RowsModel m_rows;
    QStringList m_here; // that run on this computer
    std::map<QString, Probe> m_probes;
    QTimer m_again;
    QString m_chosen;
    bool m_editing = false;
    QUrl m_was; // the one that is changed; empty: a new one
    QString m_name;
    QString m_address;
};

} // namespace updraft::fleet_ui
