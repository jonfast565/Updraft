#pragma once
// A DownloadManager on a Qt event loop with Qt signals, so tests can use QSignalSpy and QTRY_*.
#include "updraft/core/Result.h"
#include "updraft/io/QtHttpClient.h"
#include "updraft/io/QtScheduler.h"
#include "updraft/transfer/DownloadManager.h"

#include <QNetworkAccessManager>
#include <QObject>

#include <memory>

namespace updraft::test {

class TestDownloads : public QObject {
    Q_OBJECT
public:
    explicit TestDownloads(StateDb *db = nullptr, QNetworkAccessManager *nam = nullptr);
    DownloadManager &manager() { return m_dm; }
    void setOptions(const DownloadManager::Options &o) { m_dm.setOptions(o); }
    void setRequestFactory(DownloadManager::RequestFactory f) { m_dm.setRequestFactory(std::move(f)); }
    int enqueue(const DownloadRequest &r) { return m_dm.enqueue(r); }
    bool resume(int id) { return m_dm.resume(id); }
    void cancel(int id) { m_dm.cancel(id); }
    DownloadManager::State state(int id) const { return m_dm.state(id); }

signals:
    void progress(const updraft::DownloadProgress &p);
    void finished(int id, const QString &path);
    void failed(int id, const updraft::Error &error);

private:
    std::unique_ptr<QNetworkAccessManager> m_ownNam;
    io::QtHttpClient m_http;
    io::QtScheduler m_scheduler;
    DownloadManager m_dm;
};

} // namespace updraft::test

Q_DECLARE_METATYPE(updraft::DownloadProgress)
Q_DECLARE_METATYPE(updraft::Error)
