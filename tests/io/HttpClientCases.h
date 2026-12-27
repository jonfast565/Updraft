// io::HttpClient cases, run against every backend a suite names: curl on io::EventLoop here (tst_http_client), Qt's
// QNetworkAccessManager and curl on the Qt loop in tests/gui/io/tst_io_qt. Each suite defines Backends and lists the cases.
#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include "Test.h"
#include "Files.h"
#include "Urls.h"
#include "Utility.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::test::httpcases
{

using namespace std::chrono_literals;
using io::HttpClient;
using io::HttpRequest;

// One backend and the loop it runs on.
class Backend
{
public:
    virtual ~Backend() = default;
    virtual HttpClient& client() = 0;
    virtual void runUntil(const std::function<bool()>& done, int ms) = 0;
    virtual void later(int ms, std::function<void()> f) = 0;
    virtual void setProxy(const io::Proxy& p) = 0;

    virtual io::CurlHttpClient* curl() { return nullptr; }
};

// The backends a suite runs the cases on; each suite defines these.
class Backends
{
public:
    static std::vector<std::string> names();
    static std::unique_ptr<Backend> make(const std::string& name);
};

// What one exchange produced.
struct Outcome
{
    int status = 0;
    std::string body, location, xtest, url;
    bool done = false, failed = false;
    base::Error::Kind kind{};
};

class TstHttpClient
{
    std::unique_ptr<http::HttpServer> m_server;
    std::mutex m_lock;
    std::vector<http::ResponderPtr> m_held; // /slow never answers

    std::string url(const char* path) const { return "http://127.0.0.1:" + std::to_string(m_server->port()) + path; }

    static std::unique_ptr<Backend> backend()
    {
        UPDRAFT_FETCH(std::string, name);
        return Backends::make(name);
    }

    Outcome run(Backend& b, HttpRequest r, std::function<bool(const io::HttpResponse&)> onResponse = {})
    {
        Outcome o;
        HttpClient::Handlers h;
        h.onResponse = [&, onResponse](const io::HttpResponse& resp)
        {
            o.status = resp.status;
            o.location = resp.header("location");
            o.xtest = resp.header("X-Test");
            o.url = resp.url;
            return onResponse ? onResponse(resp) : true;
        };

        h.onData = [&](std::string_view chunk)
        {
            o.body += chunk;
            return true;
        };

        h.onDone = [&](const base::Error* e)
        {
            o.done = true;
            o.failed = e != nullptr;

            if (e)
            {
                o.kind = e->kind;
            }
        };

        auto call = b.client().send(std::move(r), std::move(h));
        b.runUntil(
            [&]
            {
                return o.done;
            },
            10000);
        return o;
    }

public:
    void initTestCase_data()
    {
        ::updraft::test::Rows::column("name");

        for (const std::string& name : Backends::names())
        {
            ::updraft::test::Rows::newRow(name.c_str()) << name;
        }
    }

    void initTestCase()
    {
        m_server = std::make_unique<http::HttpServer>(
            http::HttpServer::Options{},
            [this](const http::ResponderPtr& s, const http::Request& r)
            {
                if (r.path == "/hello")
                {
                    return s->send(200, "hello", { { "X-Test", "1" } });
                }

                // as an HTTP proxy: the request names the whole URL, and the proxy asks for its credentials first
                if (r.path == "http://upstream.invalid/hello")
                {
                    if (r.header("proxy-authorization") != "Basic dTpwQHNz")
                    {
                        return s->send(407, "who?", { { "Proxy-Authenticate", "Basic realm=\"p\"" } });
                    }

                    return s->send(200, "via proxy " + r.header("host"));
                }

                if (r.path == "/echo")
                {
                    return s->send(200, r.method + " " + r.body + " " + r.header("x-sent") +
                                            (r.headers.count("x-empty") ? " empty-sent" : ""));
                }

                if (r.path == "/redirect")
                {
                    return s->send(302, "moved", { { "Location", "/hello" } });
                }

                if (r.path == "/big")
                {
                    return s->send(200, std::string(1 << 20, 'b'));
                }

                if (r.path == "/slow")
                {
                    std::lock_guard g(m_lock);
                    return m_held.push_back(s);
                }

                s->send(404, "nope");
            });
        std::string err;
        REQUIRE_MESSAGE(m_server->start(&err), err.c_str());
    }

    void cleanupTestCase() { m_server.reset(); }

    // Through an HTTP proxy that wants credentials; the target host is never resolved here.
    void goesThroughAProxy()
    {
        auto b = backend();
        b->setProxy({ false, "127.0.0.1", m_server->port(), "u", "p@ss" });
        const Outcome o = run(*b, HttpRequest{ .url = "http://upstream.invalid/hello" });
        REQUIRE((o.done && !o.failed));
        UPDRAFT_COMPARE(o.status, 200);
        UPDRAFT_COMPARE(o.body, std::string("via proxy upstream.invalid"));
    }

    // curl: each request asks the resolver (io::SystemProxy in updraftd); Direct also overrides *_proxy variables.
    void checksTlsAgainstTheSystemStore()
    {
        if (!backend()->curl())
        {
            UPDRAFT_SKIP("curl only");
        }

#ifndef __APPLE__
        UPDRAFT_SKIP("macOS: the system TLS library");
#else
        // the macOS presets link the SDK's libcurl, which has Secure Transport next to LibreSSL
        UPDRAFT_COMPARE(io::CurlHttpClient::tlsBackend(), std::string("SecureTransport"));
#endif
    }

    void followsTheProxyResolver()
    {
        auto b = backend();

        if (!b->curl())
        {
            UPDRAFT_SKIP("Qt's client reads the system proxy itself");
        }

        std::vector<std::string> asked;
        b->curl()->setProxyResolver(
            [&](const std::string& u)
            {
                asked.push_back(u);

                if (u.find("upstream.invalid") != std::string::npos)
                {
                    return io::ProxyChoice::via({ false, "127.0.0.1", m_server->port(), "u", "p@ss" });
                }

                return io::ProxyChoice::direct();
            });
        const Outcome via = run(*b, HttpRequest{ .url = "http://upstream.invalid/hello" });
        UPDRAFT_COMPARE(via.body, std::string("via proxy upstream.invalid"));
        ::updraft::test::Env::set("http_proxy", "http://127.0.0.1:1"); // dead: only a request that reads it fails
        const Outcome direct = run(*b, HttpRequest{ .url = url("/hello") });
        b->curl()->setProxyResolver(
            [](const std::string&)
            {
                return io::ProxyChoice::environment();
            });
        const Outcome fromEnv = run(*b, HttpRequest{ .url = url("/hello") });
        ::updraft::test::Env::unset("http_proxy");
        UPDRAFT_COMPARE(direct.body, std::string("hello"));
        REQUIRE(fromEnv.failed);
        UPDRAFT_COMPARE(asked, (std::vector<std::string>{ "http://upstream.invalid/hello", url("/hello") }));
    }

    void getsAResponse()
    {
        auto b = backend();
        const Outcome o = run(*b, HttpRequest{ .url = url("/hello") });
        REQUIRE((o.done && !o.failed));
        UPDRAFT_COMPARE(o.status, 200);
        UPDRAFT_COMPARE(o.body, std::string("hello"));
        UPDRAFT_COMPARE(o.xtest, std::string("1"));
        UPDRAFT_COMPARE(o.url, url("/hello"));
    }

    void sendsMethodBodyAndHeaders()
    {
        auto b = backend();

        HttpRequest r
        {
            .method = "POST",
            .url = url("/echo"),
            .headers = { { "X-Sent", "yes" }, { "X-Empty", "" } },
            .body = "data"
        };

        const Outcome o = run(*b, r);
        UPDRAFT_COMPARE(o.body, std::string("POST data yes")); // an empty header is not sent
        r.method = "PUT";
        UPDRAFT_COMPARE(run(*b, r).body, std::string("PUT data yes"));
    }

    void redirectsAndErrorStatusesAreResponses()
    {
        auto b = backend();
        const Outcome r = run(*b, HttpRequest{ .url = url("/redirect") });
        REQUIRE((r.done && !r.failed));
        UPDRAFT_COMPARE(r.status, 302);
        UPDRAFT_COMPARE(r.location, std::string("/hello"));
        const Outcome n = run(*b, HttpRequest{ .url = url("/missing") });
        REQUIRE((n.done && !n.failed));
        UPDRAFT_COMPARE(n.status, 404);
        UPDRAFT_COMPARE(n.body, std::string("nope"));
    }

    void transportFailuresAreNetworkErrors()
    {
        auto b = backend();
        std::uint16_t closed = 0;

        {
            http::HttpServer probe({}, [](const http::ResponderPtr&, const http::Request&) {});
            std::string err;
            REQUIRE(probe.start(&err));
            closed = probe.port();
        }

        const Outcome o = run(*b, HttpRequest{ .url = "http://127.0.0.1:" + std::to_string(closed) + "/" });
        REQUIRE((o.done && o.failed));
        UPDRAFT_COMPARE(o.kind, base::Error::Kind::Network);
    }

    void timesOutWhenTheServerGoesQuiet()
    {
        auto b = backend();
        Outcome o;
        HttpClient::Handlers h;
        h.onDone = [&](const base::Error* e)
        {
            o.done = true;
            o.failed = e;

            if (e)
            {
                o.kind = e->kind;
            }
        };

        auto call = b->client().send(HttpRequest{ .url = url("/slow"), .timeoutMs = 300 }, std::move(h));
        b->runUntil(
            [&]
            {
                return o.done;
            },
            10000);
        REQUIRE((o.done && o.failed));
        UPDRAFT_COMPARE(o.kind, base::Error::Kind::Network);
        REQUIRE(call->timedOut());
    }

    void cancelsAndAborts()
    {
        auto b = backend();
        const Outcome c = run(*b, HttpRequest{ .url = url("/big") },
                              [](const io::HttpResponse&)
                              {
                                  return false;
                              });
        REQUIRE((c.done && c.failed));
        UPDRAFT_COMPARE(c.kind, base::Error::Kind::Cancelled);
        // abort() from inside a handler: nothing runs afterwards
        bool doneRan = false;
        int chunks = 0;
        std::shared_ptr<io::HttpCall> call;
        HttpClient::Handlers h;
        h.onData = [&](std::string_view)
        {
            ++chunks;
            call->abort();
            return true;
        };

        h.onDone = [&](const base::Error*)
        {
            doneRan = true;
        };

        call = b->client().send(HttpRequest{ .url = url("/big") }, std::move(h));
        b->runUntil(
            [&]
            {
                return chunks > 0;
            },
            10000);
        b->runUntil(
            []
            {
                return false;
            },
            200);
        UPDRAFT_COMPARE(chunks, 1);
        REQUIRE(!doneRan);
    }

    // Pull mode with a small buffer: the reader drains it at its own pace and still gets every byte.
    void pullModeReadsAtTheCallersPace()
    {
        auto b = backend();

        // shared: a drain timer may still be queued when the exchange ends
        struct Reader
        {
            std::size_t got = 0;
            bool done = false, failed = false, draining = false;
            std::shared_ptr<io::HttpCall> call;
        };

        auto st = std::make_shared<Reader>();
        Backend* be = b.get();
        auto drain = std::make_shared<std::function<void()>>();
        *drain = [st, be, w = std::weak_ptr<std::function<void()>>(drain)]
        {
            st->draining = false;

            if (st->done)
            {
                return;
            }

            st->got += st->call->read(8 * 1024).size();

            if (auto d = w.lock(); d && st->call->available() > 0)
            {
                st->draining = true;
                be->later(1, *d);
            }
        };

        HttpClient::Handlers h;
        h.onReadable = [st, be, drain]
        {
            if (!st->draining)
            {
                st->draining = true;
                be->later(1, *drain);
            }
        };

        h.onDone = [st](const base::Error* e)
        {
            st->done = true;
            st->failed = e;

            while (st->call->available() > 0)
            {
                st->got += st->call->read(64 * 1024).size(); // the rest, before it may go
            }
        };

        st->call = b->client().send(HttpRequest{ .url = url("/big"), .readBufferBytes = 16 * 1024 }, std::move(h));
        b->runUntil(
            [&]
            {
                return st->done && !st->draining;
            },
            20000);
        REQUIRE((st->done && !st->failed));
        UPDRAFT_COMPARE(st->got, std::size_t(1 << 20));
        st->call.reset();
    }

    void readsFileUrls()
    {
        auto b = backend();
        ::updraft::test::TempDir dir;
        ::updraft::test::File f(dir.filePath(std::string("a b.txt")));
        REQUIRE(f.open(::updraft::test::File::WriteOnly));
        f.write("local bytes");
        f.close();
        const std::string base = ::updraft::test::Url::fromLocalFile(dir.path()).toEncoded();
        const Outcome ok = run(*b, HttpRequest{ .url = base + "/a%20b.txt" });
        REQUIRE((ok.done && !ok.failed));
        UPDRAFT_COMPARE(ok.status, 200);
        UPDRAFT_COMPARE(ok.body, std::string("local bytes"));
        UPDRAFT_COMPARE(run(*b, HttpRequest{ .url = base + "/missing.txt" }).status, 404);
        UPDRAFT_COMPARE(run(*b, HttpRequest{ .url = base }).status, 404); // a directory
    }
};

} // namespace updraft::test::httpcases

using updraft::test::httpcases::TstHttpClient;
