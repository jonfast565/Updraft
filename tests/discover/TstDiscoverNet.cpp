// Questions and answers over real sockets of this computer, and what was found in place of an address.
#include "Detour.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/discover_net/AnswerDoor.h"
#include "updraft/discover_net/Network.h"
#include "updraft/discover_net/Seeker.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/WebSocket.h"
#include "updraft/io/Detours.h"
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/tls_openssl/OpenSsl.h"
#include "updraft/ws_client/Client.h"

#include <future>
#include <thread>

#ifndef _WIN32
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace updraft;
using namespace updraft::discover;
using base::Crypto;
using http::HttpServer;

class TstDiscoverNet
{
public:
    void aQuestionIsAnswered()
    {
        const auto key = Crypto::generateKeyPair();
        const std::string root = Crypto::randomBytes(32);
        AnswerDoor door;
        std::string err;

        const auto onQuestion = [&](const Question& question, const AnswerDoor::Asker& asker)
        {
            return question.meansFleet(root) && asker.self
                       ? Answer::make(question,
                                      { KeyFingerprint::of(root), "Mine", { "http://" + asker.here, {}, {} } },
                                      key.secretKey)
                       : std::string();
        };

        REQUIRE_MESSAGE(door.start(0, true, onQuestion, &err), err);

        const auto first = [](const Answer&)
        {
            return true;
        };

        const auto found = seeker(door, std::chrono::seconds(5)).ask(Question::fleet(random(), root), first);

        REQUIRE(found.size() == 1);
        UPDRAFT_COMPARE(found.front().place().url, std::string("http://127.0.0.1"));
        REQUIRE(found.front().key() == key.publicKey);

        const auto others = seeker(door, std::chrono::milliseconds(300)).ask(Question::fleet(random(), "x"));

        REQUIRE(others.empty());
    }

    void aBusyPortIsSaid()
    {
        AnswerDoor door;
        AnswerDoor second;
        std::string err;

        const auto silent = [](const Question&, const AnswerDoor::Asker&)
        {
            return std::string();
        };

        REQUIRE(door.start(0, true, silent, &err));
        REQUIRE(!second.start(door.port(), true, silent, &err));
        REQUIRE(err.find(std::to_string(door.port())) != std::string::npos);
        REQUIRE(second.port() == 0);
    }

    // A program started meanwhile, which goes on after the server has ended
    void aChildDoesNotKeepThePort()
    {
#ifndef _WIN32
        AnswerDoor door;
        AnswerDoor next;
        std::string err;

        const auto silent = [](const Question&, const AnswerDoor::Asker&)
        {
            return std::string();
        };

        REQUIRE(door.start(0, true, silent, &err));

        const int port = door.port();
        const pid_t child = ::fork();

        if (child == 0)
        {
            ::execl("/bin/sleep", "sleep", "20", nullptr);
            ::_exit(1);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(300)); // until it is sleep, and not a copy of this
        door.stop();

        const bool isFree = next.start(std::uint16_t(port), true, silent, &err);

        ::kill(child, SIGKILL);
        ::waitpid(child, nullptr, 0);
        REQUIRE_MESSAGE(isFree, err);
#endif
    }

    void networksKnowWhoIsNear()
    {
        const Network network{ 0xc0000217, 0xffffff00 }; // 192.0.2.23/24

        REQUIRE(network.holds(0xc0000201));
        REQUIRE(!network.holds(0xc0000301));
        REQUIRE(network.everybody() == 0xc00002ff);
        REQUIRE(!Network{}.holds(1));

        for (const Network& here : Network::here())
        {
            REQUIRE((here.mask != 0 && !Network::isLoopback(here.address)));
        }
    }

    void aDetourKeepsPathAndSafety()
    {
        const std::string from = "https://gone.example.com:8444";
        const std::string tls(64, '0');

        REQUIRE(!io::Detours::forUrl(from + "/v1/report"));
        REQUIRE(!io::Detours::set(from, { "http://192.0.2.1:8444", {} })); // never from TLS to none
        REQUIRE(!io::Detours::set(from, { "https://192.0.2.1:8444", "short" }));
        REQUIRE(!io::Detours::set(from, { "https://192.0.2.1:8444/there", {} }));

        const Detour detour(from, { "https://192.0.2.1:8444", tls });

        UPDRAFT_COMPARE(io::Detours::forUrl(from + "/v1/a%20b?c=d")->url,
                        std::string("https://192.0.2.1:8444/v1/a%20b?c=d"));
        UPDRAFT_COMPARE(io::Detours::forUrl("wss://GONE.example.com:8444/v1/live")->url,
                        std::string("wss://192.0.2.1:8444/v1/live"));
        REQUIRE(!io::Detours::forUrl("https://gone.example.com/"));
        REQUIRE(!io::Detours::forUrl("http://gone.example.com:8444/"));
    }

    void onlyTheRightKeyIsTalkedTo()
    {
        test::TempDir dir;
        HttpServer::Options options;
        std::string err;

        options.tlsCert = dir.filePath(std::string("c.pem"));
        options.tlsKey = dir.filePath(std::string("k.pem"));

        REQUIRE(tls::OpenSsl::writeSelfSigned(options.tlsCert, options.tlsKey, &err));

        const auto onRequest = [](const http::ResponderPtr& responder, const http::Request& request)
        {
            responder->send(200, request.path);
        };

        HttpServer server(options, onRequest);

        REQUIRE_MESSAGE(server.start(&err), err);

        const std::string from = "https://gone.example.com";
        const std::string to = "https://127.0.0.1:" + std::to_string(server.port());
        const std::string key = tls::OpenSsl::keyHash(options.tlsCert);

        REQUIRE(key.size() == 64);

        {
            const Detour detour(from, { to, key });

            UPDRAFT_COMPARE(get(from + "/v1/there"), std::string("/v1/there"));
            UPDRAFT_COMPARE(live(from), std::string("refused or answered"));
        }

        {
            const Detour detour(from, { to, std::string(64, '1') });

            UPDRAFT_COMPARE(get(from + "/v1/there"), std::string("error"));
            UPDRAFT_COMPARE(live(from), std::string("tls"));
        }

        const Detour detour(from, { to, {} }); // checked as usual: nobody the system trusts vouches for it

        UPDRAFT_COMPARE(get(from + "/v1/there"), std::string("error"));
        UPDRAFT_COMPARE(live(from), std::string("tls"));
        REQUIRE(tls::OpenSsl::keyHash(options.tlsKey).empty());
    }

private:
    static std::string random() { return Crypto::randomBytes(Question::kRandom); }

    static Seeker seeker(const AnswerDoor& door, std::chrono::milliseconds wait)
    {
        Seeker::Options options;

        options.port = door.port();
        options.wait = wait;
        options.onlySelf = true;

        return Seeker(options);
    }

    static std::string get(const std::string& url)
    {
        io::EventLoop loop;
        io::CurlHttpClient client(loop);
        io::HttpRequest request;
        std::string answer = "error";
        io::HttpClient::Handlers handlers;

        request.url = url;
        request.timeoutMs = 5000;

        handlers.onResponse = [&](const io::HttpResponse& response)
        {
            answer = response.status == 200 ? std::string() : "error";
            return true;
        };

        handlers.onData = [&](std::string_view chunk)
        {
            answer += chunk;
            return true;
        };

        handlers.onDone = [&](const base::Error* error)
        {
            answer = error ? "error" : answer;
            loop.stop();
        };

        const auto call = client.send(request, handlers);

        loop.run();
        return answer;
    }

    static std::string live(const std::string& url)
    {
        ws::Client::Options options;
        std::promise<std::string> ended;
        ws::Client::Events events;

        options.url = url + "/v1/live";

        events.closed = [&](const std::string& reason)
        {
            ended.set_value(reason == "tls" || reason == "unreachable" ? reason : "refused or answered");
        };

        ws::Client client(options);

        client.open(events);
        return ended.get_future().get();
    }
};

UPDRAFT_CASE(TstDiscoverNet, aQuestionIsAnswered)
UPDRAFT_CASE(TstDiscoverNet, aBusyPortIsSaid)
UPDRAFT_CASE(TstDiscoverNet, aChildDoesNotKeepThePort)
UPDRAFT_CASE(TstDiscoverNet, networksKnowWhoIsNear)
UPDRAFT_CASE(TstDiscoverNet, aDetourKeepsPathAndSafety)
UPDRAFT_CASE(TstDiscoverNet, onlyTheRightKeyIsTalkedTo)
