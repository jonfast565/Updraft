#include "updraft/db/Database.h"

#include "Registry.h"
#include "SqliteDatabase.h"

namespace updraft::db
{

void Database::registerScheme(const std::string& scheme, Factory factory)
{
    Registry::instance().add(scheme, std::move(factory));
}

bool Database::supports(const std::string& scheme)
{
    return scheme == "sqlite" || Registry::instance().find(scheme) != nullptr;
}

std::unique_ptr<Database> Database::open(const std::string& url, std::string* err)
{
    auto fail = [&](std::string why) -> std::unique_ptr<Database>
    {
        if (err)
        {
            *err = std::move(why);
        }

        return nullptr;
    };

    if (url.rfind("sqlite:", 0) == 0)
    {
        std::string path = url.substr(7);

        if (path.rfind("//", 0) == 0)
        {
            path = path.substr(2); // sqlite:///abs -> /abs
        }

        if (path.empty())
        {
            return fail("empty sqlite path");
        }

        auto db = std::make_unique<SqliteDatabase>();

        if (!db->open(path))
        {
            return fail(db->lastError());
        }

        return db;
    }

    const auto colon = url.find("://");

    if (colon == std::string::npos)
    {
        return fail("not a database url");
    }

    if (const Factory factory = Registry::instance().find(url.substr(0, colon)))
    {
        return factory(url, err);
    }

    return fail("no driver for " + url.substr(0, colon) + ":// in this program");
}

std::optional<Row> Database::queryRow(std::string_view sql, const Params& params)
{
    auto rows = query(sql, params);

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    return std::move(rows->front());
}

std::optional<Value> Database::scalar(std::string_view sql, const Params& params)
{
    auto row = queryRow(sql, params);

    if (!row || row->size() == 0)
    {
        return std::nullopt;
    }

    return row->value(0);
}

} // namespace updraft::db
