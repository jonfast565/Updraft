// +--------------------------------------------------------------------------------------------------+
// | File:        PackagerDeskBench.h                                                                 |
// | Description: The packager's model without a window, from opening a file to the finished package. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PackagerBench.h"
#include "updraft/base/Platform.h"

using namespace updraft;

struct PackagerDeskBench : test::PackagerBench
{
    test::PackagerDesk desk;
    packager_ui::RecipeModel* recipe = desk.recipe();
    packager_ui::OutputModel* output = desk.output();

    PackagerDeskBench() { take(&desk); }

    void open(const QString& path) { test::PackagerBench::open(&desk, path); }

    void make(bool yes = true) { test::PackagerBench::make(&desk, yes); }

    int tone() const { return desk.messageTone(); }

    bool here()
    {
        recipe->setSystem(base::Platform::currentPlatformId());
        return recipe->recipe().platform == base::Platform::currentPlatformId();
    }

    QString package(const QString& start) const
    {
        return dir.filePath("out/" + start + '-' + QString::fromStdString(base::Platform::currentPlatformId()) +
                            ".upkg");
    }
};
