#include "CatalogCommand.h"

#include "Question.h"
#include "TokenFile.h"
#include "Fleet.h"
#include "TrustOption.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/Policy.h"
#include "updraft/packager/AppPicture.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/publish/PolicyPublisher.h"

#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <optional>

using namespace updraft;
using base::CommandLine;
using base::Json;
using base::Text;
using publish::CatalogChanges;
using publish::CatalogEditor;
using publish::Destination;
using publish::PolicyFile;

namespace
{

constexpr int kOk = 0, kFail = 1, kUsage = 2;

int fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

int usage(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kUsage;
}

struct TextField
{
    const char *option, *field;
};

constexpr TextField kTexts[] =
{
    {
        "name",
        "name"
    },
    {
        "summary",
        "summary"
    },
    {
        "description",
        "description"
    },
    {
        "publisher",
        "publisher"
    },
    {
        "homepage",
        "homepage"
    },
    {
        "category",
        "category"
    }
};
constexpr TextField kLists[] =
{
    {
        "tags",
        "tags"
    },
    {
        "platforms",
        "platforms"
    },
    {
        "audience",
        "audience"
    }
};
constexpr TextField kFlags[] =
{
    {
        "listed",
        "listed"
    },
    {
        "approval",
        "approval"
    },
    {
        "removable",
        "removable"
    }
};

class CatalogEdit
{
public:
    explicit CatalogEdit(const CommandLine& p)
        : m_p(p),
          m_args(p.positional().begin() + 1, p.positional().end()),
          m_action(p.positional()[0])
    {}

    int run()
    {
        if (const std::string bad = place(); !bad.empty())
        {
            return usage(bad);
        }

        if (m_p.isSet("picture") && m_action != "set" && m_action != "grant")
        {
            return usage("--picture goes with grant and set");
        }

        const publish::PolicyPublisher there(m_to, m_token);
        const auto current = there.catalog();

        if (!current)
        {
            return fail(current.error().message);
        }

        auto editor = CatalogEditor::parse(current->json);

        if (!editor)
        {
            return fail(editor.error().message);
        }

        if (m_action == "show")
        {
            std::cout << (current->json.empty() ? std::string("(no catalogue yet)\n") : current->json);
            return kOk;
        }

        std::string why;

        if (!(m_trust = TrustOption::find(m_p, published(there), &why)))
        {
            return fail(why);
        }

        const bool mine =
            m_to.kind !=
            Destination::Kind::Server; // with a server it is the server that approves, and it looks for itself
        if (const std::string bad = current->json.empty()
                                        ? std::string()
                                        : m_trust->vouched(DocumentKind::Catalog, Right::kSoftware, current->json,
                                                           current->signature, base::Time::now());
            !bad.empty())
        {
            if (m_action != "approve-again")
            {
                return fail(
                    "the current catalogue does not verify: " + bad +
                    ". If its approver was revoked or replaced, look through it and approve it once more: updraftctl catalog approve-again");
            }

            if (why = mine ? Question::unverified("catalogue", bad, current->json, m_p.isSet("yes")) : std::string();
                !why.empty())
            {
                return fail(why);
            }
        }

        const auto handler = handlers().find(m_action);

        if (handler == handlers().end())
        {
            return usage("unknown catalog action '" + m_action + "'");
        }

        if (why = picture(there); !why.empty())
        {
            return fail(why);
        }

        CatalogChanges changes;

        if (why = handler->second(*this, *editor, &changes); why.empty())
        {
            why = changes.apply(&*editor, *m_trust, base::Time::now());
        }

        if (!why.empty())
        {
            return fail(why);
        }

        const int code = m_to.kind == Destination::Kind::Server ? ask(current->json, changes) : save(there, *editor);

        if (code == kOk)
        {
            withoutVersion(there, editor->catalog());
        }

        return code;
    }

private:
    using Handler = std::string (*)(const CatalogEdit&, const CatalogEditor&, CatalogChanges*);

    std::string place()
    {
        if (int(m_p.isSet("server")) + int(m_p.isSet("folder")) + int(m_p.isSet("repo")) != 1)
        {
            return "give one of --server URL (it approves), --folder DIR or --repo owner/repo";
        }

        m_to.path = m_p.value("path");
        m_to.server = m_p.value("server");

        while (m_to.server.ends_with('/'))
        {
            m_to.server.pop_back();
        }

        m_to.folder = m_p.value("folder");
        m_to.repo = m_p.value("repo");
        m_to.branch = m_p.value("branch");
        m_to.api = m_p.value("api");
        m_to.kind = m_p.isSet("server")   ? Destination::Kind::Server
                    : m_p.isSet("folder") ? Destination::Kind::Folder
                                          : Destination::Kind::GitHub;

        if (m_to.kind == Destination::Kind::Server)
        {
            m_token = FleetCommand::tokenFor(m_to.server, m_p.value("fleet-token-file"));
        }

        if (m_to.kind != Destination::Kind::GitHub)
        {
            return m_to.problem();
        }

        const char* env = std::getenv("GITHUB_TOKEN");
        m_token = m_p.isSet("token-file") ? TokenFile::text(m_p.value("token-file"))
                  : env && *env           ? std::string(env)
                                          : keys::KeyRing::shared().githubToken(m_to.api);
        return m_to.problem();
    }

    static TrustOption::Fetch published(const publish::PolicyPublisher& there)
    {
        return [&there](std::string* why) -> std::optional<TrustOption::Files>
        {
            const auto files = there.trustFiles();

            if (!files)
            {
                *why = files.error().message;
                return std::nullopt;
            }

            return TrustOption::Files
            {
                files->json,
                files->signature,
                files->roots
            };
        };
    }

    std::string arg(std::size_t n) const { return n < m_args.size() ? m_args[n] : std::string(); }

    std::string need(std::size_t n) const
    {
        return m_args.size() < n ? "not enough arguments for '" + m_action + "'" : std::string();
    }

    // ---- a grant ----

    std::string grantOf(Grant* g) const
    {
        const bool release =
            m_p.isSet("github") || m_p.isSet("vendor-installer") || m_p.isSet("vendor-host") || m_p.isSet("license");
        if (m_p.isSet("system") && release)
        {
            return "--system is for a package of the operating system; the other options are for a release";
        }

        if (m_p.isSet("system"))
        {
            g->kind = Grant::Kind::System;

            for (const std::string& one : m_p.values("system"))
            {
                const auto at = one.find('=');
                if (at == std::string::npos || !g->names.emplace(one.substr(0, at), one.substr(at + 1)).second)
                {
                    return "--system takes MANAGER=NAME, once for each of " + Text::join(Grant::managers(), ", ");
                }
            }

            return {};
        }

        g->kind = Grant::Kind::Release;
        g->repo = m_p.value("github");

        if (!m_p.isSet("vendor-installer"))
        {
            return m_p.isSet("vendor-host") || m_p.isSet("license")
                       ? "--vendor-host and --license go with --vendor-installer"
                       : std::string();
        }

        g->vendor = Grant::Vendor
        {
            m_p.values("vendor-host"),
            m_p.values("license")
        };
        return {};
    }

    std::string approve(Grant g, const CatalogEditor& e, CatalogChanges* c) const
    {
        const auto key = keys::ApprovalKey::find(m_p.value("key"));

        if (!key.ok())
        {
            return key.error;
        }

        const auto now = base::Time::now();

        if (const std::string bad =
                m_trust->approvalProblem(Right::kGrant, keys::ApprovalKey::publicKeyOf(key.key), now);
            !bad.empty())
        {
            return "machines would refuse a grant approved with this key: " + bad;
        }

        g.package = arg(0);
        g.number = e.nextNumber(g.package, now);
        g.issued = std::chrono::floor<std::chrono::seconds>(now);
        const std::string text = g.dump();
        c->add(Json()
                   .set("do", "grant")
                   .set("text", text)
                   .set("signatures", Signatures::file(DocumentKind::Grant, text, key.key)));
        return {};
    }

    std::string grant(const CatalogEditor& e, CatalogChanges* c) const
    {
        Grant g;
        std::string why = need(1);

        if (why.empty())
        {
            why = grantOf(&g);
        }

        if (why.empty())
        {
            why = approve(std::move(g), e, c);
        }

        const Json f = fields();
        if (why.empty() && f.size() > 0)
        {
            c->add(Json().set("do", "describe").set("package", arg(0)).set("fields", f));
        }

        return why;
    }

    std::string withdraw(const CatalogEditor& e, CatalogChanges* c) const
    {
        if (std::string why = need(1); !why.empty())
        {
            return why;
        }

        if (!e.catalog().find(arg(0)))
        {
            return "there is no package " + arg(0);
        }

        return approve(Grant(), e, c);
    }

    // ---- what is said about it ----

    // Made from a picture, a Mac application or a Windows program, and put beside the catalogue before that names it.
    std::string picture(const publish::PolicyPublisher& there)
    {
        const std::string from = m_p.value("picture");

        if (from.empty())
        {
            return {};
        }

        std::string why;
        const auto found = packager::AppPicture::of(from, &why);

        if (!found)
        {
            return from + ": " + why;
        }

        const auto files = pictures::IconFiles::of(*found);
        const auto put = there.publishIcon(files.png, files.plain, m_p.value("message"));

        if (!put)
        {
            return put.error().message;
        }

        m_icon = *put;
        return {};
    }

    // Only what was given; an empty text takes it away.
    Json fields() const
    {
        Json o = Json::Object{};

        for (const auto& [option, field] : kTexts)
        {
            if (m_p.isSet(option))
            {
                o.set(field, m_p.value(option).empty() ? Json() : Json(m_p.value(option)));
            }
        }

        if (m_p.isSet("picture"))
        {
            o.set("icon", m_icon.png.empty() ? Json() : Json(m_icon.png))
                .set("icon_plain", m_icon.plain.empty() ? Json() : Json(m_icon.plain));
        }

        for (const auto& [option, field] : kLists)
        {
            if (m_p.isSet(option))
            {
                o.set(field, list(m_p.value(option)));
            }
        }

        for (const auto& [option, field] : kFlags)
        {
            if (m_p.isSet(option))
            {
                o.set(field, m_p.value(option) == "on"    ? Json(true)
                             : m_p.value(option) == "off" ? Json(false)
                                                          : Json(m_p.value(option)));
            }
        }

        return o;
    }

    static Json list(const std::string& text)
    {
        Json out = Json::Array{};

        for (const std::string& one : Text::split(text, ','))
        {
            if (!one.empty())
            {
                out.push(one);
            }
        }

        return out;
    }

    static std::string add(CatalogChanges* c, const std::string& missing, Json change)
    {
        if (missing.empty())
        {
            c->add(std::move(change));
        }

        return missing;
    }

    std::string expire(CatalogChanges* c) const
    {
        std::int64_t days = 0;

        if (std::string m = need(1); !m.empty())
        {
            return m;
        }

        if (arg(0) != "never" && (!Text::toInt64(arg(0), &days) || days < 1))
        {
            return "expire takes a number of days, or never";
        }

        return add(c, {}, Json().set("do", "expire").set("days", days));
    }

    static const std::map<std::string, Handler>& handlers()
    {
        static const std::map<std::string, Handler> all
        {
            {
                "grant",
                [](const CatalogEdit& x, const CatalogEditor& e, CatalogChanges* c)
                {
                    return x.grant(e, c);
                }
            },
            {
                "withdraw",
                [](const CatalogEdit& x, const CatalogEditor& e, CatalogChanges* c)
                {
                    return x.withdraw(e, c);
                }
            },
            {
                "set",
                [](const CatalogEdit& x, const CatalogEditor&, CatalogChanges* c)
                {
                    return add(c, x.need(1),
                               Json().set("do", "describe").set("package", x.arg(0)).set("fields", x.fields()));
                }
            },
            {
                "remove",
                [](const CatalogEdit& x, const CatalogEditor&, CatalogChanges* c)
                {
                    return add(c, x.need(1), Json().set("do", "remove").set("package", x.arg(0)));
                }
            },
            {
                "category",
                [](const CatalogEdit& x, const CatalogEditor&, CatalogChanges* c)
                {
                    return add(c, x.need(2),
                               Json()
                                   .set("do", "category")
                                   .set("id", x.arg(0))
                                   .set("name", x.arg(1))
                                   .set("parent", x.m_p.value("parent")));
                }
            },
            {
                "remove-category",
                [](const CatalogEdit& x, const CatalogEditor&, CatalogChanges* c)
                {
                    return add(c, x.need(1), Json().set("do", "remove-category").set("id", x.arg(0)));
                }
            },
            {
                "collection",
                [](const CatalogEdit& x, const CatalogEditor&, CatalogChanges* c)
                {
                    return add(c, x.need(2),
                               Json()
                                   .set("do", "collection")
                                   .set("id", x.arg(0))
                                   .set("name", x.arg(1))
                                   .set("summary", x.m_p.value("summary"))
                                   .set("packages", list(x.arg(2))));
                }
            },
            {
                "remove-collection",
                [](const CatalogEdit& x, const CatalogEditor&, CatalogChanges* c)
                {
                    return add(c, x.need(1), Json().set("do", "remove-collection").set("id", x.arg(0)));
                }
            },
            {
                "expire",
                [](const CatalogEdit& x, const CatalogEditor&, CatalogChanges* c)
                {
                    return x.expire(c);
                }
            },
            {
                "approve-again",
                [](const CatalogEdit&, const CatalogEditor& e, CatalogChanges* c)
                {
                    return add(c, e.catalog().serial > 0 ? "" : "there is no catalogue to approve",
                               Json().set("do", "resign"));
                }
            },
        };

        return all;
    }

    // ---- signing it ----

    int ask(const std::string& madeFor, const CatalogChanges& changes) const
    {
        std::string why;
        const Json body = Json()
                              .set("base", madeFor.empty() ? std::string() : base::Crypto::sha256Hex(madeFor))
                              .set("changes", changes.toJson());
        const auto r =
            FleetCommand::call(m_to.server, FleetCommand::tokenFor(m_to.server, m_p.value("fleet-token-file")), "POST",
                               "/admin/catalog", body.dump(), &why);

        if (!r)
        {
            return fail(why);
        }

        std::cout << "catalogue serial " << (*r)["serial"].asInt() << " approved and published by " << m_to.server
                  << "\n";
        return kOk;
    }

    int save(const publish::PolicyPublisher& there, CatalogEditor& editor) const
    {
        const auto key = keys::ApprovalKey::find(m_p.value("key"));

        if (!key.ok())
        {
            return fail(key.error);
        }

        std::string why =
            m_trust->approvalProblem(Right::kSoftware, keys::ApprovalKey::publicKeyOf(key.key), base::Time::now());

        if (!why.empty())
        {
            return fail("machines would refuse a catalogue approved with this key: " + why);
        }

        const auto s = editor.finish(key.key, &why);

        if (!s)
        {
            return fail(why);
        }

        if (why = there.publishCatalog({ s->json, s->signature }, *m_trust, m_p.value("message")).why; !why.empty())
        {
            return fail(why);
        }

        std::cout << "catalogue serial " << s->serial << " published to " << m_to.name() << "\n";
        return kOk;
    }

    // What people would see and can't have.
    static void withoutVersion(const publish::PolicyPublisher& there, const Catalog& c)
    {
        const auto file = there.current();
        const auto policy = file && !file->json.empty() ? Policy::fromJson(file->json) : std::nullopt;
        for (const Catalog::Package& p : c.packages)
        {
            const auto g = Grant::parse(p.grant, nullptr);
            if (!g || g->kind == Grant::Kind::Withdrawn ||
                (policy && (policy->products.count(p.id) || policy->packages.count(p.id))))
            {
                continue;
            }

            std::cerr << "warning: channels.json names no version of " << p.id << ", so it can't be installed yet\n";
        }
    }

    const CommandLine& m_p;
    std::vector<std::string> m_args;
    std::string m_action, m_token;
    Destination m_to;
    publish::ServerPublisher::Icon m_icon;
    std::optional<Trust> m_trust;
};

CommandLine options()
{
    CommandLine p("updraftctl catalog", "The software a fleet offers: catalog.json beside channels.json");
    p.add({ "server", "url", "This fleet server approves and publishes, for an admin who is signed in", "" })
        .add(
        {
            "fleet-token-file", "file", "File (- = standard input) with the token for --server (default: your sign-in)",
            ""
        })
        .add({ "folder", "dir", "Instead: a folder machines get their updates from", "" })
        .add({ "repo", "owner/repo", "Instead: a GitHub repository", "" })
        .add({ "branch", "name", "With --repo", "main" })
        .add(
        {
            "token-file", "file",
            "With --repo: file with a GitHub token, - = standard input (default: $GITHUB_TOKEN, then the saved one)", ""
        })
        .add({ "api", "url", "With --repo: GitHub's address", Destination::kGitHubApi })
        .add({ "message", "text", "With --repo: the commit's message", "" })
        .add({ "path", "path", "Where the policy is; the catalogue lies beside it", "channels.json" })
        .add({ "key", "file", "The key to approve with (default: the one saved on this computer)", "" })
        .add({ "github", "owner/repo", "grant: its releases are there, instead of in the update folder", "" })
        .add({ "vendor-installer", "", "grant: the vendor's own installer may run, not only Updraft packages", "" })
        .add({ "vendor-host", "host", "grant: its downloads may come from here (repeatable)", "", {}, true })
        .add({ "license", "text", "grant: this licence is accepted for the machines (repeatable)", "", {}, true })
        .add(
        {
            "system",
            "manager=name",
            "grant: a package of the operating system, e.g. apt=firefox-esr (repeatable)",
            "",
            {},
            true
        })
        .add(
        {
            "name", "text", "What people see; an empty text takes it away. The same for the options that follow", ""
        })
        .add({ "summary", "text", "One line; also for a collection", "" })
        .add({ "description", "text", "More about it", "" })
        .add({ "publisher", "text", "Who makes it", "" })
        .add({ "homepage", "url", "Its web page", "" })
        .add({ "category", "id", "The category it is in", "" })
        .add(
        {
            "picture", "file", "Its icon: a PNG, .icns or .ico, or taken from a Mac application or Windows program", ""
        })
        .add({ "tags", "a,b", "Words to find it by", "" })
        .add({ "platforms", "a,b", "Only for these, e.g. windows-x64", "" })
        .add({ "audience", "a,b", "Only for these host groups", "" })
        .add({ "listed", "on|off", "People see it (default: on)", "" })
        .add({ "approval", "on|off", "People have to ask for it (default: off)", "" })
        .add({ "removable", "on|off", "People may remove it (default: on)", "" })
        .add(
        {
            "yes", "", "approve-again: don't ask when the catalogue does not verify; you have looked through it", ""
        })
        .add({ "parent", "id", "category: it belongs under this one", "" })
        .positionals(
            1, 4,
            "show | grant PACKAGE | withdraw PACKAGE | set PACKAGE | remove PACKAGE | category ID NAME | remove-category ID | collection ID NAME [PACKAGE,...] | remove-collection ID | expire DAYS|never | approve-again");
    TrustOption::add(&p);
    return p;
}

} // namespace

int CatalogCommand::run(const std::vector<std::string>& args)
{
    CommandLine p = options();

    std::string why;
    if (!p.parse(args, &why))
    {
        return usage(why);
    }

    if (p.helpRequested())
    {
        std::cout << p.helpText();
        return kOk;
    }

    return CatalogEdit(p).run();
}
