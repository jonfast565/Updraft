// +--------------------------------------------------------------------------------------------------+
// | File:        IdeApp.h                                                                            |
// | Description: The script IDE as an app of its own: its name, its command line and its window.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QApplication>

// The script IDE as an app of its own: its name, its command line and its window.
class IdeApp
{
public:
    explicit IdeApp(QApplication& app);
    int run();

private:
    QApplication& m_app;
};
