#pragma once
// A software catalogue for the tests to fill, and the grants in it.
#include "Test.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Signatures.h"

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
        auto it = std::find_if(catalog.packages.begin(), catalog.packages.end(),
                               [&](const auto& p)
                               {
                                   return p.id == id;
                               });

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
        std::erase_if(catalog.packages,
                      [&](const auto& p)
                      {
                          return p.id == id;
                      });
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
