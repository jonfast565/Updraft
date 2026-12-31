#include "LargeFleet.h"

#include "../support/QtKeys.h"
#include "../support/QtTestUtil.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

#include <QtQml/qqmlregistration.h>
#include <cstdio>

using namespace updraft;

base::Json LargeFleet::machine(int n, const std::string& seen)
{
    const bool bad = n % 10 == 0;
    base::Json products = base::Json::Array{};

    for (const char* p : { "alpha", "beta", "gamma" })
    {
        products.push(base::Json()
                          .set("product", p)
                          .set("installed", n % 4 ? "2.0.0" : "1.9.0")
                          .set("channel", "stable")
                          .set("install_mode", "auto"));
    }

    return base::Json()
        .set("id", id(n))
        .set("label", "Host " + std::to_string(n))
        .set("hostname", "host" + std::to_string(n) + ".example")
        .set("platform", n % 2 ? "macos-arm64" : "windows-x64")
        .set("agent", "1.2.0")
        .set("presence", n % 25 ? "Online" : "Offline")
        .set("last_seen", seen)
        .set("interval_minutes", 240)
        .set("host_groups", base::Json(base::Json::Array{ base::Json("group" + std::to_string(n % 12)) }))
        .set("tags", base::Json(base::Json::Array{ base::Json("tag" + std::to_string(n % 30)) }))
        .set("note", "")
        .set("products", std::move(products))
        .set("compliance", base::Json()
                               .set("fail", bad ? 2 : 0)
                               .set("pass", bad ? 28 : 30)
                               .set("unknown", 0)
                               .set("excepted", 0)
                               .set("rate", bad ? 0.93 : 1.0));
}

base::Json LargeFleet::machines(const std::string& seen)
{
    base::Json all = base::Json::Array{};

    for (int n = 0; n < kMachines; ++n)
    {
        all.push(machine(n, seen));
    }

    return base::Json().set("machines", std::move(all));
}

base::Json LargeFleet::commands()
{
    base::Json all = base::Json::Array{};

    for (int n = 0; n < kCommands; ++n)
    {
        base::Json targets = base::Json::Object{};

        if (n % 2)
        {
            targets.set("all", true);
        }
        else
        {
            base::Json some = base::Json::Array{};

            for (int m = 0; m < 200; ++m)
            {
                some.push(id(m));
            }

            targets.set("machines", std::move(some));
        }

        all.push(base::Json()
                     .set("id", "cmd-" + std::to_string(n))
                     .set("serial", kCommands - n)
                     .set("account", "a")
                     .set("action", "install")
                     .set("product", "alpha")
                     .set("version", "2.0.0")
                     .set("received", "2026-12-20T10:00:00Z")
                     .set("expires", "2027-12-20T10:00:00Z")
                     .set("expired", n >= 20)
                     .set("targets", std::move(targets))
                     .set("applied", 100)
                     .set("failed", 0)
                     .set("refused", 0)
                     .set("running", 0)
                     .set("open", 0));
    }

    return base::Json().set("commands", std::move(all));
}

base::Json LargeFleet::jobs()
{
    base::Json all = base::Json::Array{};

    for (int n = 0; n < kJobs; ++n)
    {
        all.push(base::Json()
                     .set("command", "cmd-" + std::to_string(n % 100))
                     .set("machine", id(n))
                     .set("action", "run-script")
                     .set("subject", "")
                     .set("sent", "2026-12-20T10:00:00Z")
                     .set("updated", "2026-12-20T10:01:00Z")
                     .set("outcome", "applied")
                     .set("code", "")
                     .set("final", true)
                     .set("exit_code", 0)
                     .set("bytes", 10));
    }

    return base::Json().set("jobs", std::move(all));
}

base::Json LargeFleet::enrollment()
{
    base::Json all = base::Json::Array{};

    const std::string key = base::Crypto::toBase64(base::Crypto::generateKeyPair().publicKey);
    for (int n = 0; n < kMachines; ++n)
    {
        all.push(base::Json()
                     .set("machine", id(n))
                     .set("access", "open")
                     .set("enrolled", "2026-12-01T10:00:00Z")
                     .set("key", key));
    }

    return base::Json().set("machines", std::move(all)).set("codes", base::Json(base::Json::Array{}));
}
