// +--------------------------------------------------------------------------------------------------+
// | File:        MainConsole.h                                                                       |
// | Description: The window on the console's core.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/secret_store/SecretStore.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include <QString>
#include <QThread>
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
    static int run(QApplication& app, QSettings& settings, const QUrl& url,
                   const std::shared_ptr<secret_store::SecretStore>& store);
    static QThread* signIn(fleet_ui::ConsoleCore& core, const QUrl& url,
                           std::shared_ptr<secret_store::SecretStore> store);
};
