// +--------------------------------------------------------------------------------------------------+
// | File:        PortalLink.h                                                                        |
// | Description: The portal client for windows: client::PortalClient on a Qt reactor, its listener   |
// |              turned into signals, and its pictures decoded.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/client/PortalClient.h"
#include "updraft/io/QtReactor.h"
#include "updraft/quick_style/PictureShelf.h"
#include "updraft/ui/Export.h"
#include "updraft/ui_style/Working.h"

#include <QObject>
#include <QStringList>

namespace updraft::ui
{

// The portal client for windows: client::PortalClient on a Qt reactor, its listener turned into signals, and its
// pictures decoded.
class UPDRAFT_UI_EXPORT PortalLink : public QObject
{
    Q_OBJECT
public:
    explicit PortalLink(const QStringList& agents, QObject* parent = nullptr);

    client::PortalClient& client() { return m_client; }

    const client::PortalClient& client() const { return m_client; }

    // client().call() for what a person asked for: the window shows that it runs.
    void ask(const std::string& method, const base::Json& params, std::function<void(const ipc::Reply&)> then);

    quick_style::PictureShelf& pictures() { return m_pictures; }

signals:
    void changed();
    void progressed(const QString& id);
    void detailed(const QString& id);
    void answered(const QString& verb, const QString& id, const QString& why);
    void happened(const QString& event); // of the self-service

private:
    static std::vector<std::string> names(const QStringList& l);
    io::QtReactor m_reactor; // before the client, which runs on it
    client::PortalClient m_client;
    quick_style::PictureShelf m_pictures;
    ui_style::Working::Mark m_checking; // while the agent looks for updates
};

} // namespace updraft::ui
