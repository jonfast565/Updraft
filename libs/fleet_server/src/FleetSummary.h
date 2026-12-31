// +--------------------------------------------------------------------------------------------------+
// | File:        FleetSummary.h                                                                      |
// | Description: GET /admin/fleet: per product, what each machine runs now (its last successful      |
// |              install, or its latest snapshot), how the newest version is doing, which errors     |
// |              happen where, which machines have gone quiet and what waits to install.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <map>
#include <string>
#include <utility>
#include <vector>

// GET /admin/fleet: per product, what each machine runs now (its last successful install, or its latest snapshot), how
// the newest version is doing, which errors happen where, which machines have gone quiet and what waits to install.
class FleetSummary
{
public:
    struct Filter
    {
        std::string product; // "" = every product
        std::string channel; // "" = every channel
        int staleDays = 7;
    };

    explicit FleetSummary(updraft::db::Database& db)
        : m_db(db)
    {}

    updraft::base::Json build(const Filter& f, updraft::base::TimePoint now) const; // {"products":[...]}

private:
    using Json = updraft::base::Json;

    struct Machine
    {
        std::string version;
        std::string channel;
        std::string lastSeen;
    };

    struct Ready
    {
        std::string version;
        std::string reason;
        std::string at;
        std::string machine;
    };

    struct Product
    {
        std::map<std::string, Machine> machines;
        std::map<std::string, int> outcomes;
        std::map<std::pair<std::string, std::string>, int> failures; // (version, error_code) -> count
        int rollbacks = 0;
        std::map<std::string, std::pair<int, int>> attempts; // version -> (attempts, failed)
        std::vector<Ready> ready;
    };

    using Products = std::map<std::string, Product>;

    void addReports(Products& products, const Filter& f) const;
    void addSnapshots(Products& products, const Filter& f) const;
    static void addReport(Product& p, const updraft::db::Row& q);
    static Json productJson(const std::string& name, const Product& p, const Filter& f,
                            updraft::base::TimePoint staleBefore);
    static int machinesJson(const Product& p, const Filter& f, updraft::base::TimePoint staleBefore, Json* versions,
                            Json* stale);
    static Json failuresJson(const Product& p);
    static void addReady(Json& product, const Product& p, const Filter& f);
    static void addNewest(Json& product, const Product& p);

    updraft::db::Database& m_db;
};
