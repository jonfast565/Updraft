#include "Requests.h"

#include "Request.h"
#include "updraft/base/CommandLine.h"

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
        Request r
        {
            method
        };

        if (pos.size() > 1)
        {
            r.params.set("limit", toInt(pos[1]));
        }

        return std::optional<Request>(r);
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

        Request r
        {
            method
        };

        r.params.set("product", pos[1]);

        if (pos.size() > 2)
        {
            r.params.set("version", pos[2]);
        }

        return r;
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

        Request r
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
            r.params.set("job", toInt(pos[1]));
        }
        else
        {
            r.params.set("command", pos[1]);
        }

        return r;
    };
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
            [](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
            {
                if (pos.size() != 3)
                {
                    return std::nullopt;
                }

                Request r
                {
                    "install"
                };

                r.params.set("product", pos[1]).set("version", pos[2]);
                return r;
            }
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
            [](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
            {
                if (pos.size() != 2)
                {
                    return std::nullopt;
                }

                Request r
                {
                    "cancel"
                };

                r.params.set("job", toInt(pos[1]));
                return r;
            }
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
            [](const std::vector<std::string>& pos, const base::CommandLine& p) -> std::optional<Request>
            {
                auto r = product("approve")(pos, p);

                if (r)
                {
                    r->params.set("when", p.isSet("at")        ? p.value("at")
                                          : p.isSet("tonight") ? std::string("window")
                                                               : std::string("now"));
                }

                return r;
            }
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
            [](const std::vector<std::string>& pos, const auto&) -> std::optional<Request>
            {
                if (pos.size() != 2)
                {
                    return std::nullopt;
                }

                Request r
                {
                    "postponeRestart"
                };

                r.params.set("minutes", toInt(pos[1]));
                return r;
            }
        },
    };

    return kTable;
}
