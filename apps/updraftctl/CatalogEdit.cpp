#include "CatalogEdit.h"

#include "FleetCommand.h"
#include "Question.h"
#include "TokenFile.h"
#include "TrustOption.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Signatures.h"
#include "updraft/packager/AppPicture.h"
#include "updraft/pictures/IconFiles.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyPublisher.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <optional>

using namespace updraft;

int CatalogEdit::run()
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

    auto editor = publish::CatalogEditor::parse(current->json);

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

    if (why = problemOf(*current); !why.empty())
    {
        return fail(why);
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

    publish::CatalogChanges changes;

    if (why = handler->second(*this, *editor, &changes); why.empty())
    {
        why = changes.apply(&*editor, *m_trust, base::Time::now());
    }

    if (!why.empty())
    {
        return fail(why);
    }

    const int code =
        m_to.kind == publish::Destination::Kind::Server ? ask(current->json, changes) : save(there, *editor);

    if (code == kOk)
    {
        withoutVersion(there, editor->catalog());
    }

    return code;
}

std::string CatalogEdit::problemOf(const publish::PolicyFile& current) const
{
    const std::string bad = current.json.empty() ? std::string()
                                                 : m_trust->vouched(DocumentKind::Catalog, Right::kSoftware,
                                                                    current.json, current.signature, base::Time::now());

    if (bad.empty())
    {
        return {};
    }

    if (m_action != "approve-again")
    {
        return "the current catalogue does not verify: " + bad +
               ". If its approver was revoked or replaced, look through it and approve it once more: updraftctl catalog approve-again";
    }

    // with a server it is the server that approves, and it looks for itself
    const bool mine = m_to.kind != publish::Destination::Kind::Server;

    return mine ? Question::unverified("catalogue", bad, current.json, m_p.isSet("yes")) : std::string();
}

std::string CatalogEdit::place()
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
    m_to.kind = m_p.isSet("server")   ? publish::Destination::Kind::Server
                : m_p.isSet("folder") ? publish::Destination::Kind::Folder
                                      : publish::Destination::Kind::GitHub;

    if (m_to.kind == publish::Destination::Kind::Server)
    {
        m_token = FleetCommand::tokenFor(m_to.server, m_p.value("fleet-token-file"));
    }

    if (m_to.kind != publish::Destination::Kind::GitHub)
    {
        return m_to.problem();
    }

    const char* env = std::getenv("GITHUB_TOKEN");

    m_token = m_p.isSet("token-file") ? TokenFile::text(m_p.value("token-file"))
              : env && *env           ? std::string(env)
                                      : keys::KeyRing::shared().githubToken(m_to.api);
    return m_to.problem();
}

TrustOption::Fetch CatalogEdit::published(const publish::PolicyPublisher& there)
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

std::string CatalogEdit::grantOf(Grant* grant) const
{
    const bool release =
        m_p.isSet("github") || m_p.isSet("vendor-installer") || m_p.isSet("vendor-host") || m_p.isSet("license");
    if (m_p.isSet("system") && release)
    {
        return "--system is for a package of the operating system; the other options are for a release";
    }

    if (m_p.isSet("system"))
    {
        return systemGrant(grant);
    }

    grant->kind = Grant::Kind::Release;
    grant->repo = m_p.value("github");

    if (!m_p.isSet("vendor-installer"))
    {
        return m_p.isSet("vendor-host") || m_p.isSet("license")
                   ? "--vendor-host and --license go with --vendor-installer"
                   : std::string();
    }

    grant->vendor = Grant::Vendor
    {
        m_p.values("vendor-host"),
        m_p.values("license")
    };
    return {};
}

std::string CatalogEdit::systemGrant(Grant* grant) const
{
    grant->kind = Grant::Kind::System;

    for (const std::string& one : m_p.values("system"))
    {
        const auto at = one.find('=');
        if (at == std::string::npos || !grant->names.emplace(one.substr(0, at), one.substr(at + 1)).second)
        {
            return "--system takes MANAGER=NAME, once for each of " + base::Text::join(Grant::managers(), ", ");
        }
    }

    return {};
}

std::string CatalogEdit::approve(Grant g, const publish::CatalogEditor& e, publish::CatalogChanges* c) const
{
    const auto key = keys::ApprovalKey::find(m_p.value("key"));

    if (!key.ok())
    {
        return key.error;
    }

    const auto now = base::Time::now();

    if (const std::string bad = m_trust->approvalProblem(Right::kGrant, keys::ApprovalKey::publicKeyOf(key.key), now);
        !bad.empty())
    {
        return "machines would refuse a grant approved with this key: " + bad;
    }

    g.package = arg(0);
    g.number = e.nextNumber(g.package, now);
    g.issued = std::chrono::floor<std::chrono::seconds>(now);

    const std::string text = g.dump();

    c->add(base::Json()
               .set("do", "grant")
               .set("text", text)
               .set("signatures", Signatures::file(DocumentKind::Grant, text, key.key)));
    return {};
}

std::string CatalogEdit::grant(const publish::CatalogEditor& e, publish::CatalogChanges* c) const
{
    Grant grant;
    std::string why = need(1);

    if (why.empty())
    {
        why = grantOf(&grant);
    }

    if (why.empty())
    {
        why = approve(std::move(grant), e, c);
    }

    const base::Json json = fields();
    if (why.empty() && json.size() > 0)
    {
        c->add(base::Json().set("do", "describe").set("package", arg(0)).set("fields", json));
    }

    return why;
}

std::string CatalogEdit::withdraw(const publish::CatalogEditor& e, publish::CatalogChanges* c) const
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

std::string CatalogEdit::picture(const publish::PolicyPublisher& there)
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

base::Json CatalogEdit::fields() const
{
    base::Json object = base::Json::Object{};

    for (const auto& [option, field] : kTexts)
    {
        if (m_p.isSet(option))
        {
            object.set(field, m_p.value(option).empty() ? base::Json() : base::Json(m_p.value(option)));
        }
    }

    if (m_p.isSet("picture"))
    {
        object.set("icon", m_icon.png.empty() ? base::Json() : base::Json(m_icon.png))
            .set("icon_plain", m_icon.plain.empty() ? base::Json() : base::Json(m_icon.plain));
    }

    for (const auto& [option, field] : kLists)
    {
        if (m_p.isSet(option))
        {
            object.set(field, list(m_p.value(option)));
        }
    }

    for (const auto& [option, field] : kFlags)
    {
        if (m_p.isSet(option))
        {
            object.set(field, m_p.value(option) == "on"    ? base::Json(true)
                              : m_p.value(option) == "off" ? base::Json(false)
                                                           : base::Json(m_p.value(option)));
        }
    }

    return object;
}

base::Json CatalogEdit::list(const std::string& text)
{
    base::Json out = base::Json::Array{};

    for (const std::string& one : base::Text::split(text, ','))
    {
        if (!one.empty())
        {
            out.push(one);
        }
    }

    return out;
}

std::string CatalogEdit::expire(publish::CatalogChanges* c) const
{
    std::int64_t days = 0;

    if (std::string text = need(1); !text.empty())
    {
        return text;
    }

    if (arg(0) != "never" && (!base::Text::toInt64(arg(0), &days) || days < 1))
    {
        return "expire takes a number of days, or never";
    }

    return add(c, {}, base::Json().set("do", "expire").set("days", days));
}

const std::map<std::string, CatalogEdit::Handler>& CatalogEdit::handlers()
{
    static const std::map<std::string, Handler> all
    {
        {
            "grant",
            [](const CatalogEdit& x, const publish::CatalogEditor& e, publish::CatalogChanges* c)
            {
                return x.grant(e, c);
            }
        },
        {
            "withdraw",
            [](const CatalogEdit& x, const publish::CatalogEditor& e, publish::CatalogChanges* c)
            {
                return x.withdraw(e, c);
            }
        },
        {
            "set",
            [](const CatalogEdit& x, const publish::CatalogEditor&, publish::CatalogChanges* c)
            {
                return add(c, x.need(1),
                           base::Json().set("do", "describe").set("package", x.arg(0)).set("fields", x.fields()));
            }
        },
        {
            "remove",
            [](const CatalogEdit& x, const publish::CatalogEditor&, publish::CatalogChanges* c)
            {
                return add(c, x.need(1), base::Json().set("do", "remove").set("package", x.arg(0)));
            }
        },
        {
            "category",
            [](const CatalogEdit& x, const publish::CatalogEditor&, publish::CatalogChanges* c)
            {
                return add(c, x.need(2),
                           base::Json()
                               .set("do", "category")
                               .set("id", x.arg(0))
                               .set("name", x.arg(1))
                               .set("parent", x.m_p.value("parent")));
            }
        },
        {
            "remove-category",
            [](const CatalogEdit& x, const publish::CatalogEditor&, publish::CatalogChanges* c)
            {
                return add(c, x.need(1), base::Json().set("do", "remove-category").set("id", x.arg(0)));
            }
        },
        {
            "collection",
            [](const CatalogEdit& x, const publish::CatalogEditor&, publish::CatalogChanges* c)
            {
                return add(c, x.need(2),
                           base::Json()
                               .set("do", "collection")
                               .set("id", x.arg(0))
                               .set("name", x.arg(1))
                               .set("summary", x.m_p.value("summary"))
                               .set("packages", list(x.arg(2))));
            }
        },
        {
            "remove-collection",
            [](const CatalogEdit& x, const publish::CatalogEditor&, publish::CatalogChanges* c)
            {
                return add(c, x.need(1), base::Json().set("do", "remove-collection").set("id", x.arg(0)));
            }
        },
        {
            "expire",
            [](const CatalogEdit& x, const publish::CatalogEditor&, publish::CatalogChanges* c)
            {
                return x.expire(c);
            }
        },
        {
            "approve-again",
            [](const CatalogEdit&, const publish::CatalogEditor& e, publish::CatalogChanges* c)
            {
                return add(c, e.catalog().serial > 0 ? "" : "there is no catalogue to approve",
                           base::Json().set("do", "resign"));
            }
        },
    };

    return all;
}

int CatalogEdit::ask(const std::string& madeFor, const publish::CatalogChanges& changes) const
{
    std::string why;
    const base::Json body = base::Json()
                                .set("base", madeFor.empty() ? std::string() : base::Crypto::sha256Hex(madeFor))
                                .set("changes", changes.toJson());
    const auto answer =
        FleetCommand::call(m_to.server, FleetCommand::tokenFor(m_to.server, m_p.value("fleet-token-file")), "POST",
                           "/admin/catalog", body.dump(), &why);

    if (!answer)
    {
        return fail(why);
    }

    std::cout << "catalogue serial " << (*answer)["serial"].asInt() << " approved and published by " << m_to.server
              << "\n";
    return kOk;
}

int CatalogEdit::save(const publish::PolicyPublisher& there, publish::CatalogEditor& editor) const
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

    const auto result = editor.finish(key.key, &why);

    if (!result)
    {
        return fail(why);
    }

    if (why = there.publishCatalog({ result->json, result->signature }, *m_trust, m_p.value("message")).why;
        !why.empty())
    {
        return fail(why);
    }

    std::cout << "catalogue serial " << result->serial << " published to " << m_to.name() << "\n";
    return kOk;
}

void CatalogEdit::withoutVersion(const publish::PolicyPublisher& there, const Catalog& c)
{
    const auto file = there.current();
    const auto policy = file && !file->json.empty() ? Policy::fromJson(file->json) : std::nullopt;
    for (const Catalog::Package& p : c.packages)
    {
        const auto grant = Grant::parse(p.grant, nullptr);
        if (!grant || grant->kind == Grant::Kind::Withdrawn ||
            (policy && (policy->products.count(p.id) || policy->packages.count(p.id))))
        {
            continue;
        }

        std::cerr << "warning: channels.json names no version of " << p.id << ", so it can't be installed yet\n";
    }
}
