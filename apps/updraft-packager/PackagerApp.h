// +--------------------------------------------------------------------------------------------------+
// | File:        PackagerApp.h                                                                       |
// | Description: The packager as an app of its own: its name, its command line and its window.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QApplication>

// The packager as an app of its own: its name, its command line and its window.
class PackagerApp
{
public:
    explicit PackagerApp(QApplication& app);
    int run();

private:
    QApplication& m_app;
};
