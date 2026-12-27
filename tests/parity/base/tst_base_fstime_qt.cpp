#include <algorithm>
#include <cctype>
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"

#include <QDir>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

#include <filesystem>

using namespace updraft::base;

class TstBaseFsTime : public QObject
{
public:
    // A colon is no part of a name on Windows, only of a drive ("C:"): Qt read some of them as one ("/:./" gave "/:")
    static bool windowsColon(const std::string& s)
    {
#ifdef Q_OS_WIN
        const std::size_t colon = s.find(':', 2);
        return colon != std::string::npos ||
               (s.size() > 1 && s[1] == ':' && !std::isalpha(static_cast<unsigned char>(s[0]))) ||
               (!s.empty() && s[0] == ':');
#else
        (void)s;
        return false;
#endif
    }

    // Windows drops a trailing dot or space from a name ("a.", "..."): ours resolves as the system does, Qt only for some
    // paths, and such names cannot be made there anyway
    static bool windowsDropsDots(const std::string& s)
    {
#ifdef Q_OS_WIN
        std::string name;
        for (const char c : s + "/")
        {
            if (c != '/' && c != '\\')
            {
                name += c;
                continue;
            }

            if (name != "." && name != ".." && !name.empty() && (name.back() == '.' || name.back() == ' '))
            {
                return true;
            }

            name.clear();
        }
#else
        (void)s;
#endif
        return false;
    }

    void cleanAndAbsolutePathsMatchQt()
    {
        QRandomGenerator r(17);
        int compared = 0;

        static const char* bits[] =
        {
            "/",  "/", "a",   "bc", ".", "..", "...", "./", "../",
            "//", "é", "x y", "\\", "~", ".a", "a.",  ":"
        };

        for (int i = 0; i < 40000; ++i)
        {
            std::string s;

            for (int n = r.bounded(7); n >= 0; --n)
            {
                s += bits[r.bounded(int(std::size(bits)))];
            }

            if (r.bounded(8) == 0)
            {
                s.clear();
            }

            // Where Qt's result is itself clean they agree; Qt sometimes was not ("/.///x" gave "//x", "..//a" stayed, "../" kept its '/')
            const QString qt = QDir::cleanPath(QString::fromStdString(s));
            const std::string mine = Fs::cleanPath(s);
            // the input as both read it: on Windows a backslash is a separator too
            std::string slashed = s;
#ifdef Q_OS_WIN
            std::replace(slashed.begin(), slashed.end(), '\\', '/');
#endif
            const auto clean = [](QString p)
            {
#ifdef Q_OS_WIN
                if (p.startsWith("//"))
                {
                    p.remove(0, 1); // a UNC root ("//server/share") is kept
                }

                if (p.size() == 3 && p[1] == ':' && p[2] == '/')
                {
                    return true; // a drive root ("C:/")
                }

                if (p.size() > 3 && p.startsWith("./") && p[3] == ':')
                {
                    p.remove(0, 2); // a name kept from reading as a drive
                }
#endif

                return !p.contains("//") && !p.contains("/./") && !p.endsWith("/.") && !p.startsWith("./") &&
                       !(p.size() > 1 && p.endsWith("/"));
            };

            // Qt also mishandled ".." after an empty segment ("..//../x" gave "../x"): inputs with "//" are only checked
            // for being clean
            if (clean(qt) && slashed.find("//") == std::string::npos && !windowsColon(slashed) && ++compared)
            {
                REQUIRE_MESSAGE(QString::fromStdString(mine) == qt, qPrintable(QString::fromStdString(s) + " -> " + qt +
                                                                               " vs " + QString::fromStdString(mine)));
            }

            REQUIRE_MESSAGE((clean(QString::fromStdString(mine)) || mine == "."), mine.c_str());
            UPDRAFT_COMPARE(Fs::cleanPath(mine), mine);

            // Qt left some of its absolute paths uncleaned ("/x/../" gave "//", "a/" kept the '/'); these are always clean.
            // A leading ':' was a Qt resource path.
            const QString qtAbs = QDir::cleanPath(QFileInfo(QString::fromStdString(s)).absoluteFilePath());
            if (!s.empty() && s[0] != ':' && clean(qtAbs) && slashed.find("//") == std::string::npos &&
                !windowsDropsDots(s) && !windowsColon(slashed))
            {
                UPDRAFT_COMPARE(QString::fromStdString(Fs::absolutePath(s)), qtAbs);
            }
        }

        REQUIRE_MESSAGE(compared > 15000, qPrintable(QString::number(compared)));
    }
};

UPDRAFT_CASE(TstBaseFsTime, cleanAndAbsolutePathsMatchQt)
