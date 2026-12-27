// +--------------------------------------------------------------------------------------------------+
// | File:        AssignedQuickWorld.h                                                                |
// | Description: The console's assignment of software, with machines that report what they have,     |
// |              lack and ask for.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "World.h"

using namespace updraft;
using namespace updraft::fleet_ui;

struct AssignedQuickWorld : test::World
{
    AssignDesk* assigned() const { return software()->assigned(); }

    AssignForm* form() const { return assigned()->form(); }

    static QString id(int i) { return QStringLiteral("00000000000000%1").arg(10 + i); }

    // Which of the catalogue it has, and what became of the rest: "" doesn't tell.
    void has(int i, const std::string& packages, const std::string& missing = "{}") const
    {
        report(R"({"type":"software","machine":")" + id(i).toStdString() + R"(","catalog":1,"manager":"","packages":)" +
               packages + R"(,"missing":)" + missing + "}");
    }

    void asksFor(int i, const char* package, const char* note) const;

    void group(int i, const char* name) const
    {
        report(R"({"type":"state","machine":")" + id(i).toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","host_groups":[")" + name + R"("],"products":[]})");
    }

    void begin(const QString& who = "alice");

    void assignTo(const QStringList& keys, bool standing) const;

    QString said(int row) const { return assigned()->rows()->rows().at(row).value("said").toString(); }
};
