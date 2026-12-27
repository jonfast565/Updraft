// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceQuickWorld.h                                                              |
// | Description: The console's compliance page with four machines of differing facts, and ways to    |
// |              edit a rule.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/FleetPeople.h"

#include <QClipboard>
#include <QFontInfo>
#include <QGuiApplication>
#include <QJsonDocument>

using namespace updraft;
using namespace updraft::fleet_ui;

struct ComplianceQuickWorld : test::FleetPeople
{
    static inline const QString kLow = "0123456789abcdef";
    static inline const QString kFull = "aaaabbbbccccdddd";
    static inline const QString kRoomy = "fedcba9876543210";
    static inline const QString kSilent = "1234123412341234";

    ComplianceQuickWorld()
    {
        machine(kLow, "Build Mac", R"({"disk.free_gb":4,"os.version":"macOS 27.2"})");
        machine(kFull, "Studio", R"({"disk.free_gb":1})");
        machine(kRoomy, "Front desk", R"({"disk.free_gb":400,"os.version":"macOS 27.1"})");
        machine(kSilent, "Lobby", R"({"cpu.percent":3})");
    }

    ComplianceDesk* compliance() const { return desk()->compliance(); }

    RuleForm* form() const { return compliance()->form(); }

    void machine(const QString& id, const std::string& label, const std::string& facts) const
    {
        report(R"({"type":"telemetry","machine":")" + id.toStdString() +
               R"(","platform":"macos-arm64","agent":"1.2.0","label":")" + label +
               R"(","host_groups":["lab"],"facts":)" + facts + "}");
    }

    void go(const QString& user, const std::string& rules = {});

    // The sheet of the rule, once it has the keyboard; and its pages, whose names the page behind it uses too.
    void openEditor(const QString& button)
    {
        click(button);
        UPDRAFT_TRY(test::QuickLook::item(w(), "rulePages"), 5000);
        test::Wait::wait(250);
    }

    void page(int i) const;

    QJsonObject saved(int i = 0) const { return core.rules().at(i).toObject(); }
};
