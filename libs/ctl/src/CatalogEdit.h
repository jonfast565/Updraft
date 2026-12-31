// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogEdit.h                                                                       |
// | Description: The updraftctl commands that read and change the software catalogue.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "TextField.h"
#include "TrustOption.h"
#include "updraft/base/CommandLine.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/publish/Destination.h"
#include "updraft/publish/PolicyPublisher.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <optional>

using namespace updraft;

class CatalogEdit
{
public:
    static constexpr int kOk = 0;

    static int usage(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kUsage;
    }

private:
    static constexpr int kFail = 1;
    static constexpr int kUsage = 2;

    static int fail(const std::string& why)
    {
        std::cerr << "error: " << why << "\n";
        return kFail;
    }

    static constexpr TextField kTexts[] =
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

    static constexpr TextField kLists[] =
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

    static constexpr TextField kFlags[] =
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

public:
    explicit CatalogEdit(const base::CommandLine& p)
        : m_p(p),
          m_args(p.positional().begin() + 1, p.positional().end()),
          m_action(p.positional()[0])
    {}

    int run();

private:
    using Handler = std::string (*)(const CatalogEdit&, const publish::CatalogEditor&, publish::CatalogChanges*);

    std::string place();
    // Why the catalogue that is there can't be worked with, or "".
    std::string problemOf(const publish::PolicyFile& current) const;

    static TrustOption::Fetch published(const publish::PolicyPublisher& there);

    std::string arg(std::size_t n) const { return n < m_args.size() ? m_args[n] : std::string(); }

    std::string need(std::size_t n) const
    {
        return m_args.size() < n ? "not enough arguments for '" + m_action + "'" : std::string();
    }

    std::string grantOf(Grant* grant) const;
    std::string systemGrant(Grant* grant) const;

    std::string approve(Grant g, const publish::CatalogEditor& e, publish::CatalogChanges* c) const;

    std::string grant(const publish::CatalogEditor& e, publish::CatalogChanges* c) const;

    std::string withdraw(const publish::CatalogEditor& e, publish::CatalogChanges* c) const;

    // Made from a picture, a Mac application or a Windows program, and put beside the catalogue before that names it.
    std::string picture(const publish::PolicyPublisher& there);

    // Only what was given; an empty text takes it away.
    base::Json fields() const;

    static base::Json list(const std::string& text);

    static std::string add(publish::CatalogChanges* c, const std::string& missing, base::Json change)
    {
        if (missing.empty())
        {
            c->add(std::move(change));
        }

        return missing;
    }

    std::string expire(publish::CatalogChanges* c) const;

    static const std::map<std::string, Handler>& handlers();

    int ask(const std::string& madeFor, const publish::CatalogChanges& changes) const;

    int save(const publish::PolicyPublisher& there, publish::CatalogEditor& editor) const;

    // What people would see and can't have.
    static void withoutVersion(const publish::PolicyPublisher& there, const Catalog& c);

    const base::CommandLine& m_p;
    std::vector<std::string> m_args;
    std::string m_action;
    std::string m_token;
    publish::Destination m_to;
    publish::ServerPublisher::Icon m_icon;
    std::optional<Trust> m_trust;
};
