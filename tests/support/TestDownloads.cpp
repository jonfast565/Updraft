#include "TestDownloads.h"

namespace updraft::test
{

TestDownloads::TestDownloads(StateDb* db, io::HttpClient* http)
    : m_ownHttp(http ? nullptr : std::make_unique<io::CurlHttpClient>(TestLoop::loop())),
      m_dm(http ? *http : *m_ownHttp, TestLoop::loop(), db)
{
    TestLoop::install();

    DownloadManager::Events events;

    events.progress = [this](const DownloadProgress& p)
    {
        progress(p);
    };

    events.finished = [this](int id, const std::string& path)
    {
        finished(id, path);
    };

    events.failed = [this](int id, const base::Error& err)
    {
        failed(id, err);
    };

    m_dm.setEvents(std::move(events));
}

} // namespace updraft::test
