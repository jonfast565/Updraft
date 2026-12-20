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
    // remove() takes files and links (a link's target stays) but never a folder; removeTree() takes everything
    void removeAndRemoveTree()
    {
        using updraft::base::Fs;
        const updraft::base::ScratchDir d;
        const std::string root = d.path(), file = root + "/f", sub = root + "/a/b", link = root + "/l";
        REQUIRE((Fs::makeDirs(sub) && Fs::writeFileAtomic(file, "x") && Fs::writeFileAtomic(sub + "/g", "y")));
        std::error_code ec;
        std::filesystem::create_symlink(Fs::path(file), Fs::path(link), ec);
        REQUIRE(!ec);
        REQUIRE((Fs::remove(link) && Fs::existsAny(file)));
        REQUIRE((Fs::remove(file) && !Fs::existsAny(file)));
        REQUIRE(Fs::remove(root + "/never-there"));
        REQUIRE((!Fs::remove(root + "/a") && Fs::existsAny(sub + "/g")));
        REQUIRE((Fs::removeTree(root + "/a") && !Fs::existsAny(root + "/a")));
        REQUIRE(Fs::freeBytes(root + "/not/yet") > 0);
    }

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

    void isoRoundTrip()
    {
        const auto t = Time::parseIso("2026-12-18T09:30:05.123Z");
        REQUIRE(t);
        UPDRAFT_COMPARE(Time::toIso(*t, true), std::string("2026-12-18T09:30:05.123Z"));
        UPDRAFT_COMPARE(Time::toIso(*t), std::string("2026-12-18T09:30:05Z"));
        UPDRAFT_COMPARE(*Time::parseIso("2026-12-18T10:30:05.123+01:00"), *t);
        UPDRAFT_COMPARE(*Time::parseIso("2024-02-29T00:00:00Z"), *Time::parseIso("2024-02-28T23:00:00-01:00"));
        const auto n = Time::now();
        UPDRAFT_COMPARE(*Time::parseIso(Time::toIso(n, true)), n);
    }
    void isoRejects()
    {
        for (const char *s : {"", "2026-12-18", "2026-12-18T09:30:05", "2026-02-30T00:00:00Z", "2026-12-18T24:00:00Z", "2026-12-18T09:30:05.Z",
                              "2026-12-18T09:30:05Zjunk", "2026-12-18 09:30:05Z", "2026-1a-18T09:30:05Z", "2026-12-18T09:30:05+0100"})
            REQUIRE_MESSAGE(!Time::parseIso(s), s);
    }
    void files()
    {
        QTemporaryDir dir;
        const std::string base = dir.path().toStdString();
        const std::string f = base + "/a/b/c.txt";
        REQUIRE(Fs::makeDirs(base + "/a/b"));
        REQUIRE(!Fs::existsAny(f));
        REQUIRE(Fs::writeFileAtomic(f, std::string("hello\0world", 11)));
        UPDRAFT_COMPARE(*Fs::readFile(f, 100), std::string("hello\0world", 11));
        std::filesystem::permissions(f, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
        REQUIRE(Fs::writeFileAtomic(f, "new"));
#ifndef _WIN32
        UPDRAFT_COMPARE(int(std::filesystem::status(f).permissions() & std::filesystem::perms::all), 0600);   // not widened by the umask
#endif
        UPDRAFT_COMPARE(*Fs::readFile(f, 100), std::string("new"));
        std::string err;
        REQUIRE((!Fs::readFile(f, 2, &err) && !err.empty()));
        REQUIRE(!Fs::readFile(base + "/missing", 10));
        std::filesystem::create_symlink(base + "/nowhere", base + "/dangling");
        REQUIRE(Fs::existsAny(base + "/dangling"));
        UPDRAFT_COMPARE(std::distance(std::filesystem::directory_iterator(base + "/a/b"), {}), 1L);   // no temp file left behind
    }

    void scratchDirIsPrivateAndGoesAway()
    {
        std::string path;
        {
            const updraft::base::ScratchDir d;
            REQUIRE(d.isValid());
            path = d.path();
            const auto perms = std::filesystem::status(updraft::base::Fs::path(path)).permissions();
            UPDRAFT_COMPARE(perms & std::filesystem::perms::all, std::filesystem::perms::owner_all);
            REQUIRE(updraft::base::Fs::makeDirs(path + "/a/b"));
            REQUIRE(updraft::base::Fs::writeFileAtomic(path + "/a/b/f", "x"));
            const updraft::base::ScratchDir other;
            REQUIRE(other.path() != path);
        }
        REQUIRE(!updraft::base::Fs::existsAny(path));
    }

    void sharedAndPrivateWrites()
    {
        using updraft::base::Fs;
        const updraft::base::ScratchDir d;
        namespace fs = std::filesystem;
        const auto mode = [](const std::string &p) { return fs::status(Fs::path(p)).permissions() & fs::perms::all; };
        REQUIRE(Fs::writeFileAtomic(d.path() + "/key", "s", Fs::Access::Private));
        UPDRAFT_COMPARE(mode(d.path() + "/key"), fs::perms::owner_read | fs::perms::owner_write);
        REQUIRE(Fs::writeFileAtomic(d.path() + "/new", "n"));
        UPDRAFT_COMPARE(mode(d.path() + "/new"), fs::perms::owner_read | fs::perms::owner_write);
        REQUIRE(Fs::writeFileAtomic(d.path() + "/shared", "p", Fs::Access::KeepOrShared));
        REQUIRE((mode(d.path() + "/shared") & fs::perms::owner_read) != fs::perms::none);
        fs::permissions(Fs::path(d.path() + "/shared"), fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read);
        REQUIRE(Fs::writeFileAtomic(d.path() + "/shared", "q", Fs::Access::KeepOrShared));   // a replaced file keeps its mode
        UPDRAFT_COMPARE(mode(d.path() + "/shared"), fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read);
        REQUIRE(Fs::writeFileAtomic(d.path() + "/shared", "r", Fs::Access::Private));         // unless it must be private
        UPDRAFT_COMPARE(mode(d.path() + "/shared"), fs::perms::owner_read | fs::perms::owner_write);
    }
};

UPDRAFT_CASE(TstBaseFsTime, removeAndRemoveTree)
UPDRAFT_CASE(TstBaseFsTime, cleanAndAbsolutePathsMatchQt)
UPDRAFT_CASE(TstBaseFsTime, isoRoundTrip)
UPDRAFT_CASE(TstBaseFsTime, isoRejects)
UPDRAFT_CASE(TstBaseFsTime, files)
UPDRAFT_CASE(TstBaseFsTime, scratchDirIsPrivateAndGoesAway)
UPDRAFT_CASE(TstBaseFsTime, sharedAndPrivateWrites)
