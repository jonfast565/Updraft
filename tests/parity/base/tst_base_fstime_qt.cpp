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

class TstBaseFsTime : public QObject {
public:

    void cleanAndAbsolutePathsMatchQt()
    {
        QRandomGenerator r(17);
        int compared = 0;
        static const char *bits[] = {"/", "/", "a", "bc", ".", "..", "...", "./", "../", "//", "é", "x y", "\\", "~", ".a", "a.", ":"};
        for (int i = 0; i < 40000; ++i) {
            std::string s;
            for (int n = r.bounded(7); n >= 0; --n) s += bits[r.bounded(int(std::size(bits)))];
            if (r.bounded(8) == 0) s.clear();
            // Where Qt's result is itself clean they agree; Qt sometimes was not ("/.///x" gave "//x", "..//a" stayed, "../" kept its '/')
            const QString qt = QDir::cleanPath(QString::fromStdString(s));
            const std::string mine = Fs::cleanPath(s);
            const auto clean = [](const QString &p) { return !p.contains("//") && !p.contains("/./") && !p.endsWith("/.") && !p.startsWith("./") && !(p.size() > 1 && p.endsWith("/")); };
            // Qt also mishandled ".." after an empty segment ("..//../x" gave "../x"): inputs with "//" are only checked
            // for being clean
            if (clean(qt) && s.find("//") == std::string::npos && ++compared) REQUIRE_MESSAGE(QString::fromStdString(mine) == qt, qPrintable(QString::fromStdString(s) + " -> " + qt + " vs " + QString::fromStdString(mine)));
            REQUIRE_MESSAGE((clean(QString::fromStdString(mine)) || mine == "."), mine.c_str());
            UPDRAFT_COMPARE(Fs::cleanPath(mine), mine);
            // Qt left some of its absolute paths uncleaned ("/x/../" gave "//", "a/" kept the '/'); these are always clean.
            // A leading ':' was a Qt resource path.
            const QString qtAbs = QDir::cleanPath(QFileInfo(QString::fromStdString(s)).absoluteFilePath());
            if (!s.empty() && s[0] != ':' && clean(qtAbs) && s.find("//") == std::string::npos) UPDRAFT_COMPARE(QString::fromStdString(Fs::absolutePath(s)), qtAbs);
        }
        REQUIRE_MESSAGE(compared > 15000, qPrintable(QString::number(compared)));
    }



};

UPDRAFT_CASE(TstBaseFsTime, cleanAndAbsolutePathsMatchQt)
