// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareQuickWorld.h                                                                |
// | Description: The console's software page with machines that report different versions of the     |
// |              same products.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../support/FleetPeople.h"

using namespace updraft;
using namespace updraft::fleet_ui;

struct SoftwareQuickWorld : test::FleetPeople
{
    SoftwareDesk* software() const { return desk()->software(); }

    void machine(int i, const std::string& products) const
    {
        report(R"({"type":"state","machine":"00000000000000)" + std::to_string(10 + i) +
               R"(","platform":"macos-arm64","agent":"1.2.0","products":[)" + products + "]}");
    }

    static std::string product(const std::string& name, const std::string& version, const std::string& more = {})
    {
        return R"({"product":")" + name + R"(","installed":")" + version +
               R"(","channel":"stable","install_mode":"auto")" + more + "}";
    }

    void fill() const
    {
        machine(0, product("acme-app", "2.1.0") + "," + product("viewer", "1.0.0"));
        machine(1, product("acme-app", "2.0.0"));
        machine(2, product("acme-app", "2.0.0", R"(,"delivery":"vendor")"));
        machine(3, product("acme-app", "1.9.0"));
    }

    void go()
    {
        desk()->setPlace(ConsoleDesk::Software);
        desk()->software()->setView(SoftwareDesk::Installed);
        client.refresh();
    }

    software_ui::SoftwareShelf::State state() const { return desk()->software()->shelf()->state(); }
};
