#include "KeepUpdatedCommand.h"

#include "ServiceSetup.h"

#include "updraft/base/AppPaths.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io/SystemProxy.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <iostream>

using namespace updraft;
using agent::OwnSetup;
using base::Json;

namespace
{

constexpr std::size_t kMaxRequest = 64 * 1024;

} // namespace

int KeepUpdatedCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return 1;
}

void KeepUpdatedCommand::with(OwnSetup::Place place, const Job& job)
{
    io::EventLoop loop;
    io::CurlHttpClient http(loop);

    http.setProxyResolver(&io::SystemProxy::forUrl);

    OwnSetup setup(std::move(place), http);

    const auto begin = [&]
    {
        const auto done = [&]
        {
            loop.stop();
        };

        job(setup, done);
    };

    loop.post(begin);
    loop.run();
}

int KeepUpdatedCommand::look(Scope scope)
{
    Json said;

    const auto ask = [&said](OwnSetup& setup, const std::function<void()>& done)
    {
        said.set("why", setup.whyNot());

        if (setup.whyNot() == OwnSetup::kNoSource)
        {
            done();
            return;
        }

        const auto looked = [&said, done](bool open)
        {
            said.set("open", open);
            done();
        };

        setup.look(looked);
    };

    with(OwnSetup::usual(scope), ask);
    std::cout << said.dump() << "\n";
    return 0;
}

bool KeepUpdatedCommand::readToken(const std::string& file, const std::string& sha256, std::string* token,
                                   std::string* why)
{
    const auto text = base::Fs::readFile(file, kMaxRequest, why);

    base::Fs::remove(file);

    if (!text)
    {
        return false;
    }

    const auto request = base::Crypto::sha256Hex(*text) == sha256 ? Json::parse(*text) : std::nullopt;

    if (!request || !(*request)["token"].isString())
    {
        *why = "the request is not the one that was made in the window";

        return false;
    }

    *token = (*request)["token"].asString();

    return true;
}

int KeepUpdatedCommand::turnOn(Scope scope, const std::string& token)
{
    int code = 1;

    const auto begin = [&](OwnSetup& setup, const std::function<void()>& done)
    {
        const auto checked = [&setup, &code, scope, done](const std::string& why)
        {
            const std::string problem = why.empty() ? setup.begin() : why;
            if (!problem.empty())
            {
                fail(problem);
                done();
                return;
            }

            code = ServiceSetup::here().start(base::AppPaths::configFile(scope), scope);

            if (code != 0)
            {
                setup.undo();
            }

            done();
        };

        setup.check(token, base::Time::now(), checked);
    };

    with(OwnSetup::usual(scope), begin);
    return code;
}

int KeepUpdatedCommand::run(const base::CommandLine& c, Scope scope)
{
    if (c.isSet("look"))
    {
        return look(scope);
    }

    std::string token;
    std::string why;

    return readToken(c.value("request"), c.value("sha256"), &token, &why) ? turnOn(scope, token) : fail(why);
}
