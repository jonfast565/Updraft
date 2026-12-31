// +--------------------------------------------------------------------------------------------------+
// | File:        KnownServers.h                                                                      |
// | Description: The fleet servers this person signs in to, each with a name of theirs, in the app's |
// |              own settings.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

#include <QList>
#include <QString>
#include <QUrl>

namespace updraft::fleet_ui
{

// The fleet servers this person signs in to, each with a name of theirs, in the app's own settings. No secret is among
// them. Without settings nothing is kept.
class UPDRAFT_FLEET_FORMS_EXPORT KnownServers
{
public:
    static constexpr int kMost = 50;
    static constexpr int kLongestName = 60;

    struct Server
    {
        QUrl url;
        QString name; // "" = its host stands for it
    };

    static QList<Server> all();
    static void put(const Server& server, const QUrl& instead = {}); // in the place of `instead`, else at the end
    static void remove(const QUrl& url);
    static void used(const QUrl& url); // it goes on the list when it isn't there
    static QString nameOf(const QUrl& url);
    static bool same(const QUrl& a, const QUrl& b); // however they are spelled; localhost is 127.0.0.1

private:
    static void keep(const QList<Server>& servers);
    static int find(const QList<Server>& servers, const QUrl& url);
};

} // namespace updraft::fleet_ui
