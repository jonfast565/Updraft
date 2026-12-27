// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseQuickBench.h                                                                 |
// | Description: The console's packager pane, from opening a file to publishing it as a release.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "World.h"

using namespace updraft;

struct ReleaseQuickBench : test::World
{
    packager_ui::PackagerDesk* packager = desk()->packager();
    packager_ui::OutputModel* output = packager->output();

    void open() const;

    void publish() const;
};
