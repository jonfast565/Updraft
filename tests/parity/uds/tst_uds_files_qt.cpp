#include "updraft/uds/Files.h"

#include "../../support/TestUtil.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// The Qt helpers uds::Files replaced, kept to run the same steps on twin trees.
namespace reference
{

using namespace updraft;

QFileDevice::Permissions fromMode(int m)
{
    struct Bit
    {
        int mode;
        QFileDevice::Permission perm;
    };

    static constexpr Bit kBits[] =
    {
        {
            0400,
            QFileDevice::ReadOwner
        },
        {
            0200,
            QFileDevice::WriteOwner
        },
        {
            0100,
            QFileDevice::ExeOwner
        },
        {
            0040,
            QFileDevice::ReadGroup
        },
        {
            0020,
            QFileDevice::WriteGroup
        },
        {
            0010,
            QFileDevice::ExeGroup
        },
        {
            0004,
            QFileDevice::ReadOther
        },
        {
            0002,
            QFileDevice::WriteOther
        },
        {
            0001,
            QFileDevice::ExeOther
        },
    };

    QFileDevice::Permissions p;

    for (const Bit& b : kBits)
    {
        if (m & b.mode)
        {
            p |= b.perm;
        }
    }

    return p;
}

bool ensureParent(const QString& path, QString* err)
{
    const QString parent = QFileInfo(path).absolutePath();

    if (QFileInfo(parent).isDir())
    {
        return true;
    }

    if (QDir().mkpath(parent))
    {
        return true;
    }

    if (err)
    {
        *err = QStringLiteral("cannot create directory %1").arg(parent);
    }

    return false;
}

bool removeFileOrLink(const QString& path)
{
    const QFileInfo fi(path);
    if (fi.isSymLink() || fi.isFile())
    {
        return QFile::remove(path);
    }

    return false;
}

// Qt asks what this user may do, not what the mode says: to root a read-only file is writable, and so is its copy.
// The mode root has to put back; -1 for anybody else, or when there is no such file.
int modeForRoot(const QString& path)
{
#ifndef _WIN32
    struct stat st;
    if (::geteuid() == 0 && ::stat(QFile::encodeName(path).constData(), &st) == 0)
    {
        return int(st.st_mode & 07777);
    }
#else
    Q_UNUSED(path);
#endif
    return -1;
}

void putBack(const QString& path, int mode)
{
#ifndef _WIN32
    if (mode >= 0)
    {
        (void)::chmod(QFile::encodeName(path).constData(), mode_t(mode));
    }
#else
    Q_UNUSED(path);
    Q_UNUSED(mode);
#endif
}

void sameMode(const QString& from, const QString& to)
{
    QFile::setPermissions(to, QFileInfo(from).permissions());
    putBack(to, modeForRoot(from));
}

bool copyFile(const QString& from, const QString& to, QString* err)
{
    if (!ensureParent(to, err))
    {
        return false;
    }

    if (QFileInfo(to).isSymLink() || QFileInfo::exists(to))
    {
        QFile::remove(to);
    }

    QFile src(from);
    if (!src.copy(to))
    {
        if (err)
        {
            *err = QStringLiteral("cannot copy %1 to %2: %3").arg(from, to, src.errorString());
        }

        return false;
    }

    sameMode(from, to);
    return true;
}

bool copyTree(const QString& from, const QString& to, QString* err)
{
    const QFileInfo fi(from);
    if (fi.isSymLink() || fi.isFile())
    {
        return copyFile(from, to, err);
    }

    if (!QDir().mkpath(to))
    {
        if (err)
        {
            *err = QStringLiteral("cannot create %1").arg(to);
        }

        return false;
    }

    QDirIterator it(from, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext())
    {
        it.next();

        if (!copyTree(it.filePath(), to + u'/' + it.fileName(), err))
        {
            return false;
        }
    }

    sameMode(from, to);
    return true;
}

bool removeTree(const QString& path, QString* err)
{
    const QFileInfo fi(path);

    if (fi.isSymLink() || fi.isFile())
    {
        if (!QFile::remove(path))
        {
            if (err)
            {
                *err = QStringLiteral("cannot remove %1").arg(path);
            }

            return false;
        }

        return true;
    }

    if (!fi.exists())
    {
        return true;
    }

    // Make sure read-only directories can be emptied (restored from backup with their old mode afterwards).
    QFile::setPermissions(path,
                          fi.permissions() | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadOwner);

    if (!QDir(path).removeRecursively())
    {
        if (err)
        {
            *err = QStringLiteral("cannot remove directory %1").arg(path);
        }

        return false;
    }

    return true;
}

bool moveTree(const QString& from, const QString& to, QString* err)
{
    if (!ensureParent(to, err))
    {
        return false;
    }

    const QFileInfo fi(from);
    if (fi.isDir() && !fi.isSymLink())
    {
        if (QDir().rename(from, to))
        {
            return true;
        }
    }
    else if (QFile::rename(from, to))
    {
        return true;
    }

    // Different volumes (backup dir vs. install dir): copy, then remove the source.
    if (!copyTree(from, to, err))
    {
        return false;
    }

    return removeTree(from, err);
}

bool installFile(const QString& src, const QString& dest, const QString& expectedSha256, int mode, QString* err,
                 const std::function<void(qint64)>& onChunk)
{
    QFile in(src);

    if (!in.open(QIODevice::ReadOnly))
    {
        if (err)
        {
            *err = QStringLiteral("cannot read %1: %2").arg(src, in.errorString());
        }

        return false;
    }

    if (!ensureParent(dest, err))
    {
        return false;
    }

    QSaveFile out(dest);

    if (!out.open(QIODevice::WriteOnly))
    {
        if (err)
        {
            *err = QStringLiteral("cannot write %1: %2").arg(dest, out.errorString());
        }

        return false;
    }

    QCryptographicHash h(QCryptographicHash::Sha256);
    QByteArray buf(1 << 20, Qt::Uninitialized);
    qint64 n;

    while ((n = in.read(buf.data(), buf.size())) > 0)
    {
        h.addData(QByteArrayView(buf.constData(), n));

        if (out.write(buf.constData(), n) != n)
        {
            out.cancelWriting();

            if (err)
            {
                *err = QStringLiteral("write failed for %1: %2").arg(dest, out.errorString());
            }

            return false;
        }

        if (onChunk)
        {
            onChunk(n);
        }
    }

    if (n < 0)
    {
        out.cancelWriting();

        if (err)
        {
            *err = QStringLiteral("read failed for %1").arg(src);
        }

        return false;
    }

    if (!expectedSha256.isEmpty() && QString::fromLatin1(h.result().toHex()) != expectedSha256)
    {
        out.cancelWriting();

        if (err)
        {
            *err = QStringLiteral("payload file %1 does not match its recorded checksum").arg(src);
        }

        return false;
    }

    if (mode >= 0)
    {
        out.setPermissions(fromMode(mode));
    }
    else
    {
        out.setPermissions(QFileInfo(src).permissions() | QFileDevice::WriteOwner);
    }

    if (!out.commit())
    {
        if (err)
        {
            *err = QStringLiteral("cannot finalize %1: %2").arg(dest, out.errorString());
        }

        return false;
    }

    return true;
}

bool makeSymlink(const QString& target, const QString& linkPath, QString* err)
{
#ifdef Q_OS_UNIX
    if (::symlink(QFile::encodeName(target).constData(), QFile::encodeName(linkPath).constData()) == 0)
    {
        return true;
    }

    if (err)
    {
        *err = QStringLiteral("cannot create symlink %1 -> %2").arg(linkPath, target);
    }

    return false;
#else
    Q_UNUSED(target);
    Q_UNUSED(linkPath);

    if (err)
    {
        *err = QStringLiteral("symlinks are not supported on this platform");
    }

    return false;
#endif
}

bool writeFile(const QString& path, const QByteArray& data, int keepMode, QString* err)
{
    if (!ensureParent(path, err))
    {
        return false;
    }

    const int before = modeForRoot(path);
    QSaveFile f(path);

    if (!f.open(QIODevice::WriteOnly))
    {
        if (err)
        {
            *err = QStringLiteral("cannot write %1: %2").arg(path, f.errorString());
        }

        return false;
    }

    if (f.write(data) != data.size() || !f.commit())
    {
        if (err)
        {
            *err = QStringLiteral("cannot write %1: %2").arg(path, f.errorString());
        }

        return false;
    }

    putBack(path, before);

    if (keepMode >= 0)
    {
        QFile::setPermissions(path, fromMode(keepMode));
    }

    return true;
}

bool readFileLimited(const QString& path, qint64 maxBytes, QByteArray* out, QString* err)
{
    QFile f(path);

    if (!f.open(QIODevice::ReadOnly))
    {
        if (err)
        {
            *err = QStringLiteral("cannot read %1: %2").arg(path, f.errorString());
        }

        return false;
    }

    if (f.size() > maxBytes)
    {
        if (err)
        {
            *err = QStringLiteral("%1 is larger than %2 bytes").arg(path).arg(maxBytes);
        }

        return false;
    }

    *out = f.readAll();
    return true;
}

} // namespace reference

using updraft::uds::Files;

namespace
{

// Two identical trees, one per implementation, and a snapshot to compare them.
class Twins
{
public:
    Twins()
    {
        for (QTemporaryDir* d : { &m_a, &m_b })
        {
            build(d->path());
        }
    }

    QString a(const QString& rel) const { return m_a.path() + u'/' + rel; }

    std::string b(const QString& rel) const { return (m_b.path() + u'/' + rel).toStdString(); }

    QStringList stdTree() const { return snapshot(m_b.path()); }

    QString differences() const
    {
        const QStringList x = snapshot(m_a.path()), y = snapshot(m_b.path());

        if (x == y)
        {
            return {};
        }

        QStringList d;

        for (const QString& l : x)
        {
            if (!y.contains(l))
            {
                d << "qt only: " + l;
            }
        }

        for (const QString& l : y)
        {
            if (!x.contains(l))
            {
                d << "std only: " + l;
            }
        }

        return d.join("\n");
    }

private:
    static void put(const QString& p, const QByteArray& data, int mode)
    {
        QDir().mkpath(QFileInfo(p).path());
        QFile f(p);

        if (!f.open(QIODevice::WriteOnly))
        {
            qFatal("cannot build the test tree");
        }

        f.write(data);
        f.close();
        ::chmod(QFile::encodeName(p).constData(), mode_t(mode));
    }

    static void build(const QString& r)
    {
        put(r + "/f.txt", "hello\n", 0644);
        put(r + "/x.sh", "#!/bin/sh\n", 0755);
        put(r + "/ro.txt", "ro", 0444);
        put(r + "/d/one", "1", 0600);
        put(r + "/d/sub/two", "22", 0640);
        put(r + "/d/.hidden", "h", 0644);
        put(r + "/dest/old", "old", 0644);
        put(r + "/existing.txt", "previous", 0600);
        QFile::link("f.txt", r + "/link-file");
        QFile::link("d", r + "/link-dir");
        QFile::link("nowhere", r + "/dangling");
        QFile::link("d/one", r + "/d/link-in");
    }

    static QStringList snapshot(const QString& root)
    {
        QStringList out;

        QDirIterator it(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                        QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            const QString p = it.next();
            struct stat st{};
            ::lstat(QFile::encodeName(p).constData(), &st);
            QString line = p.mid(root.size()) + QStringLiteral(" mode=%1").arg(st.st_mode & 07777, 0, 8);

            if (S_ISLNK(st.st_mode))
            {
                line += " -> " + QFile::symLinkTarget(p).mid(QFileInfo(root).canonicalFilePath().size());
            }
            else if (S_ISREG(st.st_mode))
            {
                QFile f(p);
                if (f.open(QIODevice::ReadOnly))
                {
                    line += " " + QString::fromLatin1(f.readAll().toHex());
                }
            }

            out << line;
        }

        out.sort();
        return out;
    }

    QTemporaryDir m_a, m_b;
};

} // namespace

class TstUdsFiles : public QObject
{
public:
    // A link in a tree stays a link; the Qt helpers copied what it led to, which may be a file only root can read.
    // False when this case has no link to look at.
    static bool linkCopied(Twins& t, const QString& op, const QString& from, const QString& to)
    {
        const bool itself = QFileInfo(t.a(from)).isSymLink(),
                   into = from == to || (QFileInfo::exists(t.a(to)) && QFileInfo(t.a(to)).canonicalFilePath() ==
                                                                           QFileInfo(t.a(from)).canonicalFilePath());
        const QString inner = itself ? QString() : QStringLiteral("/link-in");

        if (into || (!itself && QFileInfo(t.a(to)).isSymLink()) || Files::readLink(t.b(from + inner)).empty())
        {
            return false;
        }

        const std::string target = Files::readLink(t.b(from + inner));

        std::string err;
        const bool ok =
            op == "copyTree" ? Files::copyTree(t.b(from), t.b(to), &err) : Files::moveTree(t.b(from), t.b(to), &err);
        if (!ok)
        {
            return true; // a folder onto a file, as ever
        }

        UPDRAFT_COMPARE(Files::readLink(t.b(to + inner)), target);
        return true;
    }

    void sameTreesAndResultsAsTheQtHelpers_data()
    {
        ::updraft::test::Rows::column("op");
        ::updraft::test::Rows::column("from");
        ::updraft::test::Rows::column("to");

        const QStringList paths =
        {
            "f.txt", "x.sh", "ro.txt", "d", "d/sub", "link-file", "link-dir", "dangling", "missing", "dest",
            "existing.txt", "new/deep/file", "d/link-in"
        };

        for (const char* op :
             {
                 "copyFile", "copyTree", "moveTree", "removeTree", "removeFileOrLink", "writeFile", "writeFileKeep",
                 "installFile", "installFileMode", "installFileBadSum", "ensureParent", "makeSymlink"
             })
        {
            for (const QString& from : paths)
            {
                for (const QString& to :
                     {
                         QStringLiteral("dest"), QStringLiteral("out.txt"), QStringLiteral("existing.txt"),
                         QStringLiteral("new/deep/file"), QStringLiteral("link-file"), QStringLiteral("dangling")
                     })
                {
                    ::updraft::test::Rows::newRow(qPrintable(QString("%1 %2 %3").arg(op, from, to)))
                        << static_cast<QString>(QString(op)) << static_cast<QString>(from) << static_cast<QString>(to);
                }
            }
        }
    }

    void sameTreesAndResultsAsTheQtHelpers()
    {
        UPDRAFT_FETCH(QString, op);
        UPDRAFT_FETCH(QString, from);
        UPDRAFT_FETCH(QString, to);
        Twins t;
        QString qerr;
        std::string serr;
        bool q = false, s = false;

        // Where the Qt helpers were wrong, std must do what is right instead of what they did.
        const bool fromMissing = !QFileInfo(t.a(from)).isSymLink() && !QFileInfo::exists(t.a(from));
        if ((op == "copyTree" || op == "moveTree") && fromMissing)
        {
            const QStringList before = t.stdTree();
            REQUIRE((op == "copyTree" ? !Files::copyTree(t.b(from), t.b(to), &serr)
                                      : !Files::moveTree(t.b(from), t.b(to), &serr)));
            UPDRAFT_COMPARE(t.stdTree(),
                            before); // the Qt helpers left an empty mode-0000 folder (or zeroed an existing one)
            return;
        }

        if (op == "moveTree" && to == "dangling" && QFileInfo(t.a(from)).isFile() && !QFileInfo(t.a(from)).isSymLink())
        {
            QByteArray want;
            REQUIRE(reference::readFileLimited(t.a(from), 1 << 20, &want, &qerr));
            REQUIRE(Files::moveTree(t.b(from), t.b(to), &serr));
            std::string got;
            REQUIRE(Files::readLink(t.b(to)).empty()); // the link is replaced, as copyFile does; Qt wrote through it
            REQUIRE(Files::readFileLimited(t.b(to), 1 << 20, &got, &serr));
            UPDRAFT_COMPARE(QByteArray::fromStdString(got), want);
            REQUIRE(!Files::existsAny(t.b("nowhere")));
            return;
        }

        if (from == to && ((op == "copyFile" && QFileInfo(t.a(from)).isFile()) ||
                           ((op == "copyTree" || op == "moveTree") &&
                            (QFileInfo::exists(t.a(from)) || QFileInfo(t.a(from)).isSymLink()))))
        {
            // onto itself nothing is lost; the Qt helpers lost it. A link copied as a file becomes the file.
            const QStringList before = t.stdTree();
            const std::string want = updraft::test::readAll(t.b(from));
            REQUIRE((op == "copyFile"   ? Files::copyFile(t.b(from), t.b(to), &serr)
                     : op == "copyTree" ? Files::copyTree(t.b(from), t.b(to), &serr)
                                        : Files::moveTree(t.b(from), t.b(to), &serr)));
            UPDRAFT_COMPARE(std::string(updraft::test::readAll(t.b(to))), want);

            if (op != "copyFile")
            {
                UPDRAFT_COMPARE(t.stdTree(), before);
            }

            return;
        }

        if (op == "copyFile" && !QFileInfo(t.a(from)).isFile())
        {
            const QStringList before = t.stdTree();
            REQUIRE(!Files::copyFile(t.b(from), t.b(to), &serr));
            UPDRAFT_COMPARE(t.stdTree(),
                            before); // the Qt helpers had deleted what was there before they found nothing to copy
            return;
        }

        if ((op == "copyTree" || op == "moveTree") &&
            (QFileInfo(t.a(from)).isSymLink() || QFileInfo(t.a(from)).isDir()) && linkCopied(t, op, from, to))
        {
            return;
        }

        const QByteArray data = "new contents\n";
        const QString sum =
            QString::fromLatin1(QCryptographicHash::hash("hello\n", QCryptographicHash::Sha256).toHex());
        if (op == "copyFile")
        {
            q = reference::copyFile(t.a(from), t.a(to), &qerr);
            s = Files::copyFile(t.b(from), t.b(to), &serr);
        }
        else if (op == "copyTree")
        {
            q = reference::copyTree(t.a(from), t.a(to), &qerr);
            s = Files::copyTree(t.b(from), t.b(to), &serr);
        }
        else if (op == "moveTree")
        {
            q = reference::moveTree(t.a(from), t.a(to), &qerr);
            s = Files::moveTree(t.b(from), t.b(to), &serr);
        }
        else if (op == "removeTree")
        {
            q = reference::removeTree(t.a(from), &qerr);
            s = Files::removeTree(t.b(from), &serr);
        }
        else if (op == "removeFileOrLink")
        {
            q = reference::removeFileOrLink(t.a(from));
            s = Files::removeFileOrLink(t.b(from));
        }
        else if (op == "writeFile")
        {
            q = reference::writeFile(t.a(from), data, -1, &qerr);
            s = Files::writeFile(t.b(from), data.toStdString(), -1, &serr);
        }
        else if (op == "writeFileKeep")
        {
            q = reference::writeFile(t.a(from), data, 0751, &qerr);
            s = Files::writeFile(t.b(from), data.toStdString(), 0751, &serr);
        }
        else if (op == "installFile")
        {
            q = reference::installFile(t.a(from), t.a(to), {}, -1, &qerr, {});
            s = Files::installFile(t.b(from), t.b(to), {}, -1, &serr);
        }
        else if (op == "installFileMode")
        {
            q = reference::installFile(t.a(from), t.a(to), sum, 0700, &qerr, {});
            s = Files::installFile(t.b(from), t.b(to), sum.toStdString(), 0700, &serr);
        }
        else if (op == "installFileBadSum")
        {
            q = reference::installFile(t.a(from), t.a(to), "00", -1, &qerr, {});
            s = Files::installFile(t.b(from), t.b(to), "00", -1, &serr);
        }
        else if (op == "ensureParent")
        {
            q = reference::ensureParent(t.a(from) + "/x", &qerr);
            s = Files::ensureParent(t.b(from) + "/x", &serr);
        }
        else if (op == "makeSymlink")
        {
            q = reference::makeSymlink(from, t.a(to), &qerr);
            s = Files::makeSymlink(from.toStdString(), t.b(to), &serr);
        }

        REQUIRE_MESSAGE(
            q == s,
            qPrintable(QString("qt %1 (%2), std %3 (%4)").arg(q).arg(qerr).arg(s).arg(QString::fromStdString(serr))));
        const QString d = t.differences();
        REQUIRE_MESSAGE(d.isEmpty(), qPrintable(d));
    }
};

UPDRAFT_DATA_CASE(TstUdsFiles, sameTreesAndResultsAsTheQtHelpers)
