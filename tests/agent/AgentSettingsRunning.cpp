#include "AgentSettingsRunning.h"

#include "support/RootText.h"
#include "updraft/agent/SettingsEndpoint.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/ipc/Client.h"
#include "updraft/settings/SettingRows.h"
#include "updraft/settings/SettingsEdit.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <thread>

using namespace updraft;
using namespace updraft::agent;
using namespace updraft::settings;

AgentSettingsRunning::AgentSettingsRunning(const std::string& more)
{
    REQUIRE(base::Fs::makeDirs(state));
    REQUIRE(base::Fs::writeFileAtomic(
        file,
        json(R"({"scope":"user","root_certificate":")" UPDRAFT_TEST_ROOT
             R"(","source":{"kind":"file","url":""},"products":[])" +
             more + "}")
            .set("source", base::Json()
                               .set("kind", "https")
                               .set("url", (dir.path().front() == '/' ? "file://" : "file:///") + dir.path() + "/none"))
            .set("state_dir", state)
            .set("ipc_name", pipe)
            .set("proxy", "none")
            .dump(2),
        base::Fs::Access::Private));

    const auto work = [this]
    {
        base::Process::Options options;
        options.timeoutMs = 60000;

        options.cancelled = [this]
        {
            return over.load();
        };

        base::Process::run(UPDRAFTD_EXE, { "--config", file }, options);
    };

    thread = std::thread(work);

    const auto good = [](const base::Json&)
    {
        return true;
    };

    REQUIRE(answers(good));
}

bool AgentSettingsRunning::answers(const std::function<bool(const base::Json&)>& good, const std::string& method,
                                   const std::string& socket)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < end)
    {
        ipc::Client client;
        std::string why;
        if (client.connect(pipe + socket, 1000, &why))
        {
            const auto answer = client.call(method);

            last = answer.result;

            if (!answer.failed() && good(answer.result))
            {
                return true;
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    return false;
}

SettingRows AgentSettingsRunning::rows()
{
    const auto good = [](const base::Json&)
    {
        return true;
    };

    REQUIRE(answers(good));

    const auto rows = SettingRows::fromJson(last["settings"]);

    REQUIRE(rows);
    return *rows;
}

base::Process::Outcome AgentSettingsRunning::change(const SettingsEdit& e, const std::string& hash)
{
    REQUIRE(base::Fs::writeFileAtomic(dir.path() + "/changes", e.dump(), base::Fs::Access::Private));
    return base::Process::run(UPDRAFTD_EXE,
    {
        "settings-apply", "--config", file, "--changes", dir.path() + "/changes", "--sha256",
        hash.empty() ? base::Crypto::sha256Hex(e.dump()) : hash
    });
}
