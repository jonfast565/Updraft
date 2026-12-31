#include "Requests.h"

#include "Request.h"
#include "updraft/base/CommandLine.h"

#include <algorithm>
#include <cstdio>
#include <map>

using namespace updraft;

std::optional<Request> Requests::of(const std::vector<std::string>& pos, const base::CommandLine& p)
{
    const auto it = table().find(pos[0]);

    if (it == table().end())
    {
        return std::nullopt;
    }

    return it->second(pos, p);
}

Requests::Make Requests::plain(const char* method)
{
    return [method](const auto&, const auto&)
    {
        return Request
        {
            method
        };
    };
}

Requests::Make Requests::limited(const char* method)
{
    return [method](const std::vector<std::string>& pos, const auto&)
    {
        Request request
        {
            method
        };

        if (pos.size() > 1)
        {
            request.params.set("limit", toInt(pos[1]));
        }

        return std::optional<Request>(request);
    };
}

Requests::Make Requests::product(const char* method)
{
    return [method](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
    {
        if (pos.size() < 2)
        {
            return std::nullopt;
        }

        Request request
        {
            method
        };

        request.params.set("product", pos[1]);

        if (pos.size() > 2)
        {
            request.params.set("version", pos[2]);
        }

        return request;
    };
}

Requests::Make Requests::work(const char* method)
{
    return [method](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
    {
        if (pos.size() != 2)
        {
            return std::nullopt;
        }

        Request request
        {
            method
        };

        const auto matches = [](char c)
        {
            return c >= '0' && c <= '9';
        };

        const bool number = std::ranges::all_of(pos[1], matches);
        if (number)
        {
            request.params.set("job", toInt(pos[1]));
        }
        else
        {
            request.params.set("command", pos[1]);
        }

        return request;
    };
}

Requests::Make Requests::numbered(const char* method, const char* name)
{
    return [method, name](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
    {
        if (pos.size() != 2)
        {
            return std::nullopt;
        }

        Request request
        {
            method
        };

        request.params.set(name, toInt(pos[1]));
        return request;
    };
}

std::optional<Request> Requests::install(const std::vector<std::string>& pos, const base::CommandLine&)
{
    if (pos.size() != 3)
    {
        return std::nullopt;
    }

    Request request
    {
        "install"
    };

    request.params.set("product", pos[1]).set("version", pos[2]);
    return request;
}

std::optional<Request> Requests::approve(const std::vector<std::string>& pos, const base::CommandLine& line)
{
    auto request = product("approve")(pos, line);

    if (request)
    {
        request->params.set("when", line.isSet("at")        ? line.value("at")
                                    : line.isSet("tonight") ? std::string("window")
                                                            : std::string("now"));
    }

    return request;
}

const std::map<std::string, Requests::Make>& Requests::table()
{
    static const std::map<std::string, Make> kTable
    {
        {
            "status",
            plain("status")
        },
        {
            "products",
            plain("listProducts")
        },
        {
            "check",
            plain("checkNow")
        },
        {
            "pause",
            plain("pause")
        },
        {
            "resume",
            plain("resume")
        },
        {
            "history",
            limited("history")
        },
        {
            "jobs",
            limited("jobs")
        },
        {
            "install",
            &Requests::install
        },
        {
            "rollback",
            product("rollback")
        },
        {
            "uninstall",
            product("uninstall")
        },
        {
            "cancel",
            numbered("cancel", "job")
        },
        {
            "work",
            plain("work")
        },
        {
            "stop",
            work("stopWork")
        },
        {
            "pause-work",
            work("pauseWork")
        },
        {
            "resume-work",
            work("resumeWork")
        },
        {
            "approve",
            &Requests::approve
        },
        {
            "launch",
            product("launchInstaller")
        },
        {
            "skip",
            product("skip")
        },
        {
            "postpone-restart",
            numbered("postponeRestart", "minutes")
        },
    };

    return kTable;
}
