#pragma once
#include "updraft/github/Export.h"
#include <QDateTime>
#include <QList>
#include <QString>
#include <QUrl>

namespace updraft {

struct UPDRAFT_GITHUB_EXPORT RepoRef {
    QString owner;
    QString repo;
    static RepoRef parse(const QString &ownerSlashRepo); // "org/app"
    QString toString() const { return owner + u'/' + repo; }
    bool isValid() const { return !owner.isEmpty() && !repo.isEmpty(); }
};

struct UPDRAFT_GITHUB_EXPORT ReleaseAsset {
    qint64 id = 0;
    QString name;
    qint64 size = 0;
    QString contentType;
    QUrl apiUrl;              // .../releases/assets/{id}; use with Accept: application/octet-stream
    QUrl browserDownloadUrl;  // public repos only
};

struct UPDRAFT_GITHUB_EXPORT Release {
    qint64 id = 0;
    QString tag;
    QString name;
    bool draft = false;
    bool prerelease = false;
    QDateTime publishedAt;
    QList<ReleaseAsset> assets;

    const ReleaseAsset *asset(const QString &name) const;
};

struct UPDRAFT_GITHUB_EXPORT RateLimit {
    int limit = -1;       // -1 = unknown
    int remaining = -1;
    QDateTime reset;
};

} // namespace updraft
