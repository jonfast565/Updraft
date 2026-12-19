#include "TestDownloads.h"

namespace updraft::test {

namespace {
QNetworkAccessManager *orOwn(QNetworkAccessManager *nam, std::unique_ptr<QNetworkAccessManager> &own)
{
    if (nam) return nam;
    own = std::make_unique<QNetworkAccessManager>();
    return own.get();
}
} // namespace

TestDownloads::TestDownloads(StateDb *db, QNetworkAccessManager *nam)
    : m_http(orOwn(nam, m_ownNam)), m_dm(m_http, m_scheduler, db)
{
    qRegisterMetaType<DownloadProgress>();
    qRegisterMetaType<Error>();
    DownloadManager::Events e;
    e.progress = [this](const DownloadProgress &p) { emit progress(p); };
    e.finished = [this](int id, const std::string &path) { emit finished(id, QString::fromStdString(path)); };
    e.failed = [this](int id, const base::Error &err) { emit failed(id, Error(err)); };
    m_dm.setEvents(std::move(e));
}

} // namespace updraft::test
