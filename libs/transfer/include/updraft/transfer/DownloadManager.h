#pragma once
#include "updraft/transfer/Export.h"
#include "updraft/io/Http.h"
#include "updraft/core/Result.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QList>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QTimer;

namespace updraft {

class StateDb;

struct UPDRAFT_TRANSFER_EXPORT DownloadRequest {
    QNetworkRequest request;   // URL + headers (auth); headers are never persisted
    QString destPath;          // final path; data goes to destPath + ".part" until verified
    qint64 expectedSize = -1;  // -1 = unknown
    QString expectedSha256;    // lower-case hex; empty = no check (not recommended)
    QStringList allowedHosts;  // non-empty: every redirect hop must stay on one of these hosts
};

struct UPDRAFT_TRANSFER_EXPORT DownloadProgress {
    int id = 0;
    qint64 received = 0;
    qint64 total = -1;
    double bytesPerSec = 0;
    int attempt = 0;
};

// Resumable, verifying downloader.
// - Resumes from an existing .part file with an HTTP Range request (re-hashing the
//   bytes already on disk), restarting cleanly if the server ignores the range.
// - Retries network errors, 408/429/5xx with exponential backoff.
// - SHA-256 is computed while streaming; the .part file is renamed only after size
//   and hash match.
// - Redirects are followed manually; Authorization is dropped on cross-origin hops.
// - With a StateDb, progress is persisted so downloads can resume after a restart via
//   resume(id); supply a request factory to re-attach auth headers.
class UPDRAFT_TRANSFER_EXPORT DownloadManager : public QObject {
    Q_OBJECT
public:
    struct Options {
        int maxAttempts = 5;
        int baseRetryDelayMs = 1000;
        int maxRetryDelayMs = 60000;
        int maxConcurrent = 2;
        qint64 maxBytesPerSec = 0; // 0 = unlimited
        int progressIntervalMs = 200;
        int transferTimeoutMs = 30000; // inactivity timeout applied when the request sets none
    };
    enum class State { Queued, Active, Waiting, Done, Failed, Cancelled };
    Q_ENUM(State)

    using RequestFactory = std::function<QNetworkRequest(const QUrl &)>;

    explicit DownloadManager(QNetworkAccessManager *nam = nullptr, StateDb *db = nullptr, QObject *parent = nullptr);
    ~DownloadManager() override;

    void setOptions(const Options &o) { m_options = o; }
    const Options &options() const { return m_options; }
    void setRequestFactory(RequestFactory f) { m_factory = std::move(f); }

    int enqueue(const DownloadRequest &req);
    // Resume a download persisted in the StateDb (e.g. after a daemon restart).
    bool resume(int id);
    // Stops the transfer; the .part file is kept so a later resume() continues from it.
    void cancel(int id);
    State state(int id) const;

signals:
    void progress(const updraft::DownloadProgress &p);
    void stateChanged(int id, updraft::DownloadManager::State state);
    void finished(int id, const QString &path);
    void failed(int id, const updraft::Error &error);

private:
    struct Task;
    void pump();
    void start(Task &t);
    void startRequest(Task &t, const io::HttpRequest &req, int hopsLeft);
    void onResponseHead(Task &t);
    void redirect(Task &t, const io::HttpRequest &req, int hopsLeft);
    void readAvailable(Task &t, qint64 budget);
    void onReplyFinished(Task &t, const base::Error *error);
    void completeOrFail(Task &t);
    void retryOrFail(Task &t, const Error &e);
    void fail(Task &t, const Error &e);
    void setState(Task &t, State s, const QString &error = {});
    void emitProgress(Task &t, bool force);
    void persist(Task &t, const QString &error = {});
    void closeReply(Task &t);
    bool openPart(Task &t, bool truncate);
    Task *task(int id);

    QNetworkAccessManager *m_nam;
    std::unique_ptr<io::HttpClient> m_http;
    StateDb *m_db;
    Options m_options;
    RequestFactory m_factory;
    QHash<int, std::shared_ptr<Task>> m_tasks;
    QList<int> m_queue;
    int m_nextLocalId = 1;
};

} // namespace updraft

Q_DECLARE_METATYPE(updraft::DownloadProgress)
Q_DECLARE_METATYPE(updraft::Error)
