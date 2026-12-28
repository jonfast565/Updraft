#include "PolicyEdit.h"

#include "FleetCommand.h"
#include "GitHub.h"
#include "HttpSync.h"
#include "Question.h"
#include "ReleaseUpload.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Policy.h"
#include "updraft/model/RootChain.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/publish/WayBack.h"

#include <cstdlib>
#include <iostream>
#include <map>

using namespace updraft;

std::optional<std::string> PolicyEdit::secretKey(const base::CommandLine& p)
{
    const auto found = keys::ApprovalKey::find(p.value("key"));

    if (!found.ok())
    {
        std::cerr << "error: " << found.error << "\n";
        return std::nullopt;
    }

    return found.key;
}

int PolicyEdit::run()
{
    if (int(m_byServer) + int(m_p.isSet("file")) + int(m_p.isSet("repo")) != 1)
    {
        return ReleaseUpload::usage("give one of --server URL (it approves), --file FILE (local) or --repo owner/repo");
    }

    const auto policy = current();

    if (!policy)
    {
        return ReleaseUpload::fail(policy.error().message);
    }

    m_there = !policy->empty();

    auto editor = publish::PolicyEditor::parse(*policy);

    if (!editor)
    {
        return ReleaseUpload::fail(editor.error().message);
    }

    if (m_action == "show")
    {
        std::cout << (policy->empty() ? std::string("(no policy yet)\n") : *policy);
        return GitHub::kOk;
    }

    std::string why;

    // the server looks for itself, but not at what a person signs here
    if ((!m_byServer || m_action == "step-back") && !(m_trust = TrustOption::find(m_p, published(), &why)))
    {
        return ReleaseUpload::fail(why);
    }

    if (why = problemOf(*policy); !why.empty())
    {
        return ReleaseUpload::fail(why);
    }

    warnFromFleet();

    const auto handler = handlers().find(m_action);

    if (handler == handlers().end())
    {
        return ReleaseUpload::usage("unknown policy action '" + m_action + "'");
    }

    PolicyChanges changes;
    std::vector<std::string> warnings;

    if (why = handler->second(*this, &changes); why.empty())
    {
        why = changes.apply(&*editor, &warnings);
    }

    if (!why.empty())
    {
        return ReleaseUpload::fail(why);
    }

    for (const std::string& warning : warnings)
    {
        std::cerr << "warning: " << warning << "\n";
    }

    const std::vector<std::string> back =
        m_action == "recall" ? publish::WayBack::targets(*policy, changes, arg(0), arg(1)) : std::vector<std::string>();

    if (!m_byServer)
    {
        return keepBack(back, &*editor), save(*editor);
    }

    return saveOnServer(*policy, back, &changes);
}

std::string PolicyEdit::problemOf(const std::string& policy) const
{
    // What somebody changed without a signature that counts is never signed over; `approve-again` is for a signer
    // who has gone since.
    const std::string bad = m_byServer || policy.empty() ? std::string()
                                                         : m_trust->vouched(DocumentKind::Policy, Right::kPolicy,
                                                                            policy, signature(), base::Time::now());

    if (bad.empty())
    {
        return {};
    }

    if (m_action != "approve-again")
    {
        return "the current policy does not verify: " + bad +
               ". If its approver was revoked or replaced, look through it and approve it once more: updraftctl policy approve-again";
    }

    return Question::unverified("policy", bad, policy, m_p.isSet("yes"));
}

int PolicyEdit::saveOnServer(const std::string& policy, const std::vector<std::string>& back, PolicyChanges* changes)
{
    const std::string stay =
        back.empty() ? std::string() : letBack(back, publish::WayBack::said(policy, *changes, arg(0), arg(1)), changes);
    const int code = ask(policy, *changes);

    if (code == GitHub::kOk && !back.empty())
    {
        std::cout << (stay.empty()
                          ? "machines on it go back to " + base::Text::join(back, " or ") + " at their next check\n"
                          : stays(back, stay));
    }

    return code;
}

base::Result<std::string> PolicyEdit::current() const
{
    if (m_byServer)
    {
        std::string server = m_p.value("server");

        while (server.ends_with('/'))
        {
            server.pop_back();
        }

        io::HttpRequest req;
        req.method = "GET";
        req.url = server + "/updates/channels.json";
        req.timeoutMs = 30000;
        const HttpSync::Reply reply = HttpSync::run(std::move(req));

        if (reply.status == 404)
        {
            return std::string();
        }

        if (reply.status != 200 || !reply.error.empty())
        {
            return base::Error
            {
                base::Error::Kind::Io,
                "the fleet server hands out no policy" +
                    (reply.error.empty() ? std::string() : ": " + reply.error)
            };
        }

        return reply.body;
    }

    if (m_remote)
    {
        const auto res = GitHub(m_p).fetch(m_path, m_ref);

        if (!res)
        {
            return res.error().kind == base::Error::Kind::NotFound ? base::Result<std::string>(std::string())
                                                                   : base::Result<std::string>(res.error());
        }

        return res->bytes;
    }

    const std::string file = m_p.value("file");

    if (!exists(file))
    {
        return std::string(); // the first promotion creates the file
    }

    const auto content = read(file);

    if (!content)
    {
        return base::Error
        {
            base::Error::Kind::Io,
            "cannot read " + file
        };
    }

    return *content;
}

TrustOption::Fetch PolicyEdit::published() const
{
    if (m_byServer)
    {
        return TrustOption::fromServer(m_p.value("server"));
    }

    if (!m_remote)
    {
        return TrustOption::beside(m_p.value("file"));
    }

    return [this](std::string* why) -> std::optional<TrustOption::Files>
    {
        const std::string path = TrustFile::beside(m_path);
        const auto json = GitHub(m_p).fetch(path, m_ref);
        const auto sig = json ? GitHub(m_p).fetch(path + ".sig", m_ref) : json;

        if (!sig)
        {
            *why = sig.error().message;

            return std::nullopt;
        }

        const auto roots = GitHub(m_p).fetch(RootChain::beside(m_path), m_ref);
        return TrustOption::Files
        {
            json->bytes,
            sig->bytes,
            roots ? roots->bytes : std::string()
        };
    };
}

std::string PolicyEdit::signature() const
{
    if (!m_remote)
    {
        return read(m_p.value("file") + ".sig").value_or(std::string());
    }

    const auto res = GitHub(m_p).fetch(m_path + ".sig", m_ref);

    return res ? res->bytes : std::string();
}

void PolicyEdit::warnFromFleet() const
{
    if ((m_action != "promote" && m_action != "rollout") || !m_p.isSet("fleet-server") || m_args.empty())
    {
        return;
    }

    std::string why;
    const auto summary = FleetCommand::summary(
        m_p.value("fleet-server"), FleetCommand::tokenFor(m_p.value("fleet-server"), m_p.value("fleet-token-file")),
        m_args[0], m_channel, 7, &why);

    if (!summary)
    {
        std::cerr << "warning: could not check the fleet: " << why << "\n";
        return;
    }

    const double maxRate = m_p.isSet("max-failure-rate") ? std::atof(m_p.value("max-failure-rate").c_str()) : 0.05;
    for (const base::Json& pv : (*summary)["products"].array())
    {
        bool above = false;
        const std::string line = FleetCommand::newestVersionLine(pv, maxRate, &above);
        if (above)
        {
            std::cerr << "warning: " << m_args[0] << " " << line
                      << "; check `updraftctl fleet status` before going further\n";
        }
        else if (!line.empty())
        {
            std::cout << "fleet: " << line << "\n";
        }
    }
}

std::string PolicyEdit::promote(PolicyChanges* c) const
{
    base::Json json = change("promote").set("channel", m_channel).set("version", arg(1));
    base::Json otherJson = change("options").set("channel", m_channel);

    if (m_p.isSet("rollout"))
    {
        json.set("rollout", number("rollout"));
    }

    if (m_p.isSet("install-at"))
    {
        otherJson.set("install_at", m_p.value("install-at"));
    }

    if (m_p.isSet("predownload"))
    {
        otherJson.set("predownload", m_p.value("predownload") != "off");
    }

    if (m_p.isSet("force-after"))
    {
        otherJson.set("force_after_hours", number("force-after"));
    }

    const std::string missing = add(c, need(2), json);

    return missing.empty() && otherJson.size() > 3 ? add(c, {}, otherJson) : missing;
}

base::Json PolicyEdit::listOf(const std::string& text)
{
    base::Json list = base::Json::Array();

    for (const std::string& one : base::Text::split(text, ','))
    {
        if (!one.empty())
        {
            list.push(one);
        }
    }

    return list;
}

std::string PolicyEdit::schedule(PolicyChanges* changes) const
{
    base::Json object = base::Json::Object();

    if (m_p.isSet("install-at"))
    {
        object.set("install_at", m_p.value("install-at"));
    }

    if (m_p.isSet("at"))
    {
        object.set("at", m_p.value("at"));
    }

    if (m_p.isSet("days"))
    {
        object.set("days", listOf(m_p.value("days")));
    }

    if (m_p.isSet("duration"))
    {
        object.set("duration_minutes", number("duration"));
    }

    return add(changes, needOption(1, "group"),
               change("schedule").set("group", m_p.value("group")).set("schedule", object));
}

std::string PolicyEdit::expire(PolicyChanges* c) const
{
    std::int64_t days = 0;
    const bool good = arg(0) == "never" ||
                      (base::Text::toInt64(arg(0), &days) && days >= 1 && days <= publish::PolicyEditor::kMaxValidDays);

    if (std::string text = need(1); !text.empty())
    {
        return text;
    }

    if (!good)
    {
        return "expire takes a number of days, 1 to " + std::to_string(publish::PolicyEditor::kMaxValidDays) +
               ", or never";
    }

    return add(c, {}, base::Json().set("do", "expire").set("days", days));
}

const std::map<std::string, PolicyEdit::Handler>& PolicyEdit::handlers()
{
    using C = PolicyChanges;

    static const std::map<std::string, Handler> kHandlers
    {
        {
            "promote",
            [](const PolicyEdit& x, C* c)
            {
                return x.promote(c);
            }
        },
        {
            "schedule",
            [](const PolicyEdit& x, C* c)
            {
                return x.schedule(c);
            }
        },
        {
            "expire",
            [](const PolicyEdit& x, C* c)
            {
                return x.expire(c);
            }
        },
        {
            "next",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.need(2),
                           x.change("options")
                               .set("channel", x.m_channel)
                               .set("next", x.arg(1) == "-" ? std::string() : x.arg(1)));
            }
        },
        {
            "clear-schedule",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.needOption(1, "group"), x.change("clear-schedule").set("group", x.m_p.value("group")));
            }
        },
        {
            "rollout",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.need(2),
                           x.change("rollout").set("channel", x.m_channel).set("rollout", std::atoi(x.arg(1).c_str())));
            }
        },
        {
            "recall",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.need(2), x.change("recall").set("version", x.arg(1)).set("to", x.m_p.value("to")));
            }
        },
        {
            "step-back",
            [](const PolicyEdit& x, C* c)
            {
                return x.stepBack(c);
            }
        },
        {
            "unrecall",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.need(2), x.change("unrecall").set("version", x.arg(1)));
            }
        },
        {
            "pin",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.need(3), x.change("pin").set("who", x.arg(1)).set("version", x.arg(2)));
            }
        },
        {
            "unpin",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.need(2), x.change("unpin").set("who", x.arg(1)));
            }
        },
        {
            "override",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.needOption(2, "platform"),
                           x.change("override")
                               .set("platform", x.m_p.value("platform"))
                               .set("channel", x.m_channel)
                               .set("version", x.arg(1)));
            }
        },
        {
            "clear-override",
            [](const PolicyEdit& x, C* c)
            {
                return add(
                    c, x.needOption(1, "platform"),
                    x.change("clear-override").set("platform", x.m_p.value("platform")).set("channel", x.m_channel));
            }
        },
        {
            "approve-again",
            [](const PolicyEdit& x, C* c)
            {
                return add(c, x.m_there ? "" : "there is no policy to approve", base::Json().set("do", "resign"));
            }
        },
        {
            "renew",
            [](const PolicyEdit&, C* c)
            {
                return add(c, {}, base::Json().set("do", "renew"));
            }
        },
    };

    return kHandlers;
}

void PolicyEdit::keepBack(const std::vector<std::string>& to, publish::PolicyEditor* editor) const
{
    if (to.empty())
    {
        return;
    }

    PolicyChanges words;
    const auto key = keys::ApprovalKey::find(m_p.value("key"));
    std::string why = key.ok()
                          ? publish::WayBack::allow(arg(0), arg(1), to, key.key, *m_trust, base::Time::now(), &words)
                          : key.error;

    if (why.empty())
    {
        why = words.apply(editor);
    }

    if (!why.empty())
    {
        std::cerr << "warning: machines go back only while this policy is the one they have: " << why << "\n";
    }
}

std::string PolicyEdit::letBack(const std::vector<std::string>& to, const std::string& said, PolicyChanges* changes)
{
    const auto key = keys::ApprovalKey::find(m_p.value("key"));

    std::string why = key.error;
    if (!key.ok() || !(m_trust = TrustOption::find(m_p, published(), &why)))
    {
        return why;
    }

    if (!m_p.isSet("yes") && to != std::vector<std::string>{ m_p.value("to") })
    {
        std::cout << "Machines that have " << arg(1) << " or older may go back to " << said << " until "
                  << base::Time::toIso(base::Time::now() + std::chrono::hours(24 * StepBack::kMaxDays)).substr(0, 10)
                  << ". Approve that? [y/N] " << std::flush;

        std::string answer;
        if (!std::getline(std::cin, answer) || (answer != "y" && answer != "yes"))
        {
            return "not approved";
        }
    }

    return publish::WayBack::allow(arg(0), arg(1), to, key.key, *m_trust, base::Time::now(), changes);
}

std::string PolicyEdit::stays(const std::vector<std::string>& all, const std::string& why) const
{
    std::string out = "machines that have " + arg(1) + " keep it (" + why + "). To let them go back:\n";

    for (const std::string& to : all)
    {
        out += "  updraftctl policy step-back " + arg(0) + " " + arg(1) + " " + to + " --server " +
               m_p.value("server") + "\n";
    }

    return out;
}

std::string PolicyEdit::stepBack(PolicyChanges* c) const
{
    if (std::string text = need(3); !text.empty())
    {
        return text;
    }

    std::int64_t days = StepBack::kMaxDays;

    if (m_p.isSet("for-days") &&
        (!base::Text::toInt64(m_p.value("for-days"), &days) || days < 1 || days > StepBack::kMaxDays))
    {
        return "--for-days takes 1 to " + std::to_string(StepBack::kMaxDays);
    }

    const auto key = keys::ApprovalKey::find(m_p.value("key"));

    return key.ok()
               ? publish::WayBack::allow(arg(0), arg(1), { arg(2) }, key.key, *m_trust, base::Time::now(), c, int(days))
               : key.error;
}

int PolicyEdit::ask(const std::string& madeFor, const PolicyChanges& changes) const
{
    std::string why;
    const std::string server = m_p.value("server");
    const base::Json body = base::Json()
                                .set("base", madeFor.empty() ? std::string() : base::Crypto::sha256Hex(madeFor))
                                .set("changes", changes.toJson());
    const auto answer = FleetCommand::call(server, FleetCommand::tokenFor(server, m_p.value("fleet-token-file")),
                                           "POST", "/admin/policy", body.dump(), &why);

    if (!answer)
    {
        return ReleaseUpload::fail(why);
    }

    std::cout << "policy serial " << (*answer)["serial"].asInt() << " approved and published by " << server << "\n";
    return GitHub::kOk;
}

int PolicyEdit::save(publish::PolicyEditor& editor) const
{
    const auto key = secretKey(m_p);

    if (!key)
    {
        return GitHub::kUsage;
    }

    std::string why = m_trust->approvalProblem(Right::kPolicy, keys::ApprovalKey::publicKeyOf(*key), base::Time::now());

    if (!why.empty())
    {
        return ReleaseUpload::fail("machines would refuse a policy approved with this key: " + why);
    }

    const auto result = editor.finish(*key, &why);

    if (!result)
    {
        return ReleaseUpload::fail(why);
    }

    if (!m_remote)
    {
        const std::string file = m_p.value("file");

        if (!ReleaseUpload::write(file, result->json, &why) ||
            !ReleaseUpload::write(file + ".sig", result->signature, &why))
        {
            return ReleaseUpload::fail(why);
        }

        std::cout << "policy serial " << result->serial << " written to " << file << " (+ .sig)" << until(*result)
                  << "\n";
        return GitHub::kOk;
    }

    if (!m_p.isSet("push"))
    {
        std::cout << result->json << "\n# not pushed: add --push to publish serial " << result->serial << "\n";
        return GitHub::kOk;
    }

    const GitHub gh(m_p);

    const std::string commit = m_p.isSet("message")
                                   ? m_p.value("message")
                                   : "policy: " + m_action + " (serial " + std::to_string(result->serial) + ")";
    if (const std::string bad =
            gh.policies(m_path, m_ref).publish({ result->json, result->signature }, *m_trust, commit).why;
        !bad.empty())
    {
        return ReleaseUpload::fail(bad + "\nre-run to try again");
    }

    std::cout << "policy serial " << result->serial << " pushed to " << gh.repo().toString() << until(*result) << "\n";
    return GitHub::kOk;
}
