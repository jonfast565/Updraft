// +--------------------------------------------------------------------------------------------------+
// | File:        TablePart.h                                                                         |
// | Description: A part of the system settings that reads and changes a computer that is only a      |
// |              table.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Computer.h"
#include "updraft/base/Json.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemPart.h"

using namespace updraft;

class TablePart : public SystemPart
{
    using Is = SystemState::Is;
    using Kind = SystemItem::Kind;

public:
    static SystemItem service(const std::string& name, bool running);

public:
    explicit TablePart(Computer& c)
        : m_c(c)
    {}

    static std::string key(const SystemItem& i) { return i.readyMade() ? i.name : i.path + i.service; }

    static std::string value(const SystemItem& i)
    {
        return i.kind == Kind::Service      ? (i.running ? "running" : "off")
               : i.kind == Kind::ScreenLock ? std::to_string(i.minutes)
               : i.readyMade()              ? "on"
                                            : i.text;
    }

    Seen look(const SystemItem& i) override;

    Done apply(const SystemItem& i, const base::Json&) override { return to(key(i), base::Json(value(i))); }

    Done restore(const SystemItem& i, const base::Json& before) override { return to(key(i), before); }

private:
    Done to(const std::string& k, const base::Json& v);

    Computer& m_c;
};
