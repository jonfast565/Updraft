// +--------------------------------------------------------------------------------------------------+
// | File:        TestCatalogue.h                                                                     |
// | Description: A software catalogue that tests fill with packages and grants.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A software catalogue for the tests to fill, and the grants in it.
#include "Compare.h"
#include "Current.h"
#include "Main.h"
#include "Rows.h"
#include "Skip.h"
#include "Suite.h"
#include "Teardowns.h"
#include "Test.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Grant.h"
#include "updraft/model/Signatures.h"
#include "Wait.h"

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace updraft::test
{

class TestCatalogue
{
public:
    Catalog catalog;
    std::map<std::string, std::int64_t> numbers; // the last one of each package's grants

    static Grant release(const std::string& repo = {})
    {
        Grant g;
        g.kind = Grant::Kind::Release;
        g.repo = repo;
        return g;
    }

    static Grant vendor(std::vector<std::string> hosts = {}, std::vector<std::string> licenses = {},
                        const std::string& repo = {})
    {
        Grant g = release(repo);

        g.vendor = Grant::Vendor
        {
            std::move(hosts),
            std::move(licenses)
        };

        return g;
    }

    static Grant system(std::map<std::string, std::string> names)
    {
        Grant g;
        g.kind = Grant::Kind::System;
        g.names = std::move(names);
        return g;
    }

    // `secret` signs the grant.
    void offer(const std::string& id, Grant g, const std::string& secret, base::TimePoint issued,
               const std::function<void(Catalog::Package&)>& change = {})
    {
        const auto hasId = [&](const auto& p)
        {
            return p.id == id;
        };

        auto it = std::ranges::find_if(catalog.packages, hasId);

        if (it == catalog.packages.end())
        {
            it = catalog.packages.insert(catalog.packages.end(), Catalog::Package{});
        }

        it->id = id;

        if (it->name.empty())
        {
            it->name = "The " + id;
        }

        g.package = id;
        g.number = ++numbers[id];
        g.issued = issued;
        it->grant = g.dump();
        it->grantSignatures = Signatures::file(DocumentKind::Grant, it->grant, secret);

        if (change)
        {
            change(*it);
        }
    }

    void drop(const std::string& id)
    {
        const auto hasId = [&](const auto& p)
        {
            return p.id == id;
        };

        std::erase_if(catalog.packages, hasId);
    }

    // The next one: the file and its .sig.
    std::pair<std::string, std::string> next(const std::string& secret, base::TimePoint issued)
    {
        ++catalog.serial;
        catalog.issued = issued;
        REQUIRE_MESSAGE(catalog.problem().empty(), catalog.problem());
        const std::string text = catalog.dump();
        return { text, Signatures::file(DocumentKind::Catalog, text, secret) };
    }
};

} // namespace updraft::test
