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

                Request request
                {
                    "install"
                };

                request.params.set("product", pos[1]).set("version", pos[2]);
                return request;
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

                Request request
                {
                    "cancel"
                };

                request.params.set("job", toInt(pos[1]));
                return request;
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
                auto currentProduct = product("approve")(pos, p);

                if (currentProduct)
                {
                    currentProduct->params.set("when", p.isSet("at")        ? p.value("at")
                                                       : p.isSet("tonight") ? std::string("window")
                                                                            : std::string("now"));
                }

                return currentProduct;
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

                Request request
                {
                    "postponeRestart"
                };

                request.params.set("minutes", toInt(pos[1]));
                return request;
            }
        },
    };

    return kTable;
}
