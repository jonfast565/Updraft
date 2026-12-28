#include "support/Test.h"
#include "updraft/base/Process.h"

#include <QProcess>
#include <QRandomGenerator>
#include <QtCore>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <QCoreApplication>
#include <QObject>
#include <QString>

using updraft::base::Process;

class TstBaseProcess : public QObject
{
public:
    void splitCommandAgreesWithQt()
    {
        UPDRAFT_COMPARE(
            Process::splitCommand("codesign -s \"Developer ID Application: A O'B (T)\" {file}"),
            (std::vector<std::string>{ "codesign", "-s", "Developer ID Application: A O'B (T)", "{file}" }));
        UPDRAFT_COMPARE(Process::splitCommand("a \"\"\"b\"\"\" c"), (std::vector<std::string>{ "a", "\"b\"", "c" }));
        UPDRAFT_COMPARE(Process::splitCommand("a \"\" b \"\""), (std::vector<std::string>{ "a", "", "b", "" }));

        // Unicode spaces split words too (QChar::isSpace), and invalid UTF-8 reads as U+FFFD
        const char* alphabet[] =
        {
            "a", "b", " ", "\"", "'", "\t", "\n", "\\", "x", "{", "}", "\u00a0", "\u3000", "\u2028", "\u0085", "\u00e9",
            "\U0001F600", "\xff", "\x0b"
        };

        auto* rng = QRandomGenerator::global();
        for (int i = 0; i < 20000; ++i)
        {
            std::string cmd;

            const int n = int(rng->bounded(24));
            for (int k = 0; k < n; ++k)
            {
                cmd += alphabet[rng->bounded(int(std::size(alphabet)))];
            }

            std::vector<std::string> qt;

            for (const QString& a : QProcess::splitCommand(QString::fromStdString(cmd)))
            {
                qt.push_back(a.toStdString());
            }

            std::vector<std::string> ours = Process::splitCommand(cmd);

            std::erase(ours, std::string()); // an empty word ("") is kept, Qt drops it
            REQUIRE_MESSAGE(ours == qt, cmd.c_str());
        }
    }

    void executablePathMatchesQt()
    {
        UPDRAFT_COMPARE(QString::fromStdString(Process::executableDir()), QCoreApplication::applicationDirPath());
        UPDRAFT_COMPARE(QString::fromStdString(Process::executablePath()), QCoreApplication::applicationFilePath());
    }
};

UPDRAFT_CASE(TstBaseProcess, splitCommandAgreesWithQt)
UPDRAFT_CASE(TstBaseProcess, executablePathMatchesQt)
