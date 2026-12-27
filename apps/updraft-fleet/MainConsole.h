// +--------------------------------------------------------------------------------------------------+
// | File:        MainConsole.h                                                                       |
// | Description: The window on the console's core.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/SecretStore.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace updraft::fleet_ui
{

class ConsoleCore;

}

using namespace updraft;

// The window on the console's core.
class MainConsole
{
public:
    static int main(QApplication& app);

private:
    static int run(QApplication& app, QSettings& settings, const QUrl& url, const QString& token,
                   secret_store::SecretStore* store);
    static void signIn(fleet_ui::ConsoleCore& core, const QUrl& url, const QString& token);
};
