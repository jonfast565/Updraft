// +--------------------------------------------------------------------------------------------------+
// | File:        TestDownloads.h                                                                     |
// | Description: A download manager on the suite's loop and curl, with signals that a test can       |
// |              record.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A DownloadManager on the suite's loop (TestLoop) and curl, with signals a test::Spy records.
#include "Signal.h"
#include "TestLoop.h"
#include "updraft/base/Error.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/transfer/DownloadProgress.h"
#include "updraft/transfer/DownloadRequest.h"

#include <memory>
#include <string>

namespace updraft::test
{

class TestDownloads
{
public:
    // `http`: the client to download with (one the suite also uses elsewhere); empty: curl of its own.
    explicit TestDownloads(StateDb* db = nullptr, io::HttpClient* http = nullptr);
    TestDownloads(const TestDownloads&) = delete;
    TestDownloads& operator=(const TestDownloads&) = delete;

    DownloadManager& manager() { return m_dm; }

    void setOptions(const DownloadManager::Options& o) { m_dm.setOptions(o); }

    void setRequestFactory(DownloadManager::RequestFactory f) { m_dm.setRequestFactory(std::move(f)); }

    int enqueue(const DownloadRequest& r) { return m_dm.enqueue(r); }

    bool resume(int id) { return m_dm.resume(id); }

    void cancel(int id) { m_dm.cancel(id); }

    DownloadManager::State state(int id) const { return m_dm.state(id); }

    Signal<DownloadProgress> progress;
    Signal<int, std::string> finished;
    Signal<int, base::Error> failed;

private:
    std::unique_ptr<io::CurlHttpClient> m_ownHttp;
    DownloadManager m_dm;
};

} // namespace updraft::test
