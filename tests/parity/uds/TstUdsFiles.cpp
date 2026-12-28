#include "Twins.h"
#include "support/Rows.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/uds/Files.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QtCore>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

namespace reference
{

// The Qt helpers uds::Files replaced, kept to run the same steps on twin trees.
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

    QFileDevice::Permissions permissions;

    for (const Bit& b : kBits)
    {
        if (m & b.mode)
        {
            permissions |= b.perm;
        }
    }

    return permissions;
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

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buf(1 << 20, Qt::Uninitialized);
    qint64 n;

    while ((n = in.read(buf.data(), buf.size())) > 0)
    {
        hash.addData(QByteArrayView(buf.constData(), n));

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

    if (!expectedSha256.isEmpty() && QString::fromLatin1(hash.result().toHex()) != expectedSha256)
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
    QSaveFile file(path);

    if (!file.open(QIODevice::WriteOnly))
    {
        if (err)
        {
            *err = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
        }

        return false;
    }

    if (file.write(data) != data.size() || !file.commit())
    {
        if (err)
        {
            *err = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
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
    QFile file(path);

    if (!file.open(QIODevice::ReadOnly))
    {
        if (err)
        {
            *err = QStringLiteral("cannot read %1: %2").arg(path, file.errorString());
        }

        return false;
    }

    if (file.size() > maxBytes)
    {
        if (err)
        {
            *err = QStringLiteral("%1 is larger than %2 bytes").arg(path).arg(maxBytes);
        }

        return false;
    }

    *out = file.readAll();

    return true;
}

} // namespace reference

using updraft::uds::Files;

class TstUdsFiles : public QObject
{
public:
    // A link in a tree stays a link; the Qt helpers copied what it led to, which may be a file only root can read.
    // False when this case has no link to look at.
    static bool linkCopied(Twins& t, const QString& op, const QString& from, const QString& to)
    {
        const bool itself = QFileInfo(t.a(from)).isSymLink();
        const bool into = from == to || (QFileInfo::exists(t.a(to)) && QFileInfo(t.a(to)).canonicalFilePath() ==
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

        Twins twins;
        QString qerr;
        std::string serr;
        bool q = false;
        bool s = false;

        // Where the Qt helpers were wrong, std must do what is right instead of what they did.
        const bool fromMissing = !QFileInfo(twins.a(from)).isSymLink() && !QFileInfo::exists(twins.a(from));
        if ((op == "copyTree" || op == "moveTree") && fromMissing)
        {
            const QStringList before = twins.stdTree();

            REQUIRE((op == "copyTree" ? !Files::copyTree(twins.b(from), twins.b(to), &serr)
                                      : !Files::moveTree(twins.b(from), twins.b(to), &serr)));
            UPDRAFT_COMPARE(twins.stdTree(),
                            before); // the Qt helpers left an empty mode-0000 folder (or zeroed an existing one)
            return;
        }

        if (op == "moveTree" && to == "dangling" && QFileInfo(twins.a(from)).isFile() &&
            !QFileInfo(twins.a(from)).isSymLink())
        {
            QByteArray want;

            REQUIRE(reference::readFileLimited(twins.a(from), 1 << 20, &want, &qerr));
            REQUIRE(Files::moveTree(twins.b(from), twins.b(to), &serr));

            std::string got;

            REQUIRE(
                Files::readLink(twins.b(to)).empty()); // the link is replaced, as copyFile does; Qt wrote through it
            REQUIRE(Files::readFileLimited(twins.b(to), 1 << 20, &got, &serr));
            UPDRAFT_COMPARE(QByteArray::fromStdString(got), want);
            REQUIRE(!Files::existsAny(twins.b("nowhere")));
            return;
        }

        if (from == to && ((op == "copyFile" && QFileInfo(twins.a(from)).isFile()) ||
                           ((op == "copyTree" || op == "moveTree") &&
                            (QFileInfo::exists(twins.a(from)) || QFileInfo(twins.a(from)).isSymLink()))))
        {
            // onto itself nothing is lost; the Qt helpers lost it. A link copied as a file becomes the file.
            const QStringList before = twins.stdTree();
            const std::string want = updraft::test::readAll(twins.b(from));

            REQUIRE((op == "copyFile"   ? Files::copyFile(twins.b(from), twins.b(to), &serr)
                     : op == "copyTree" ? Files::copyTree(twins.b(from), twins.b(to), &serr)
                                        : Files::moveTree(twins.b(from), twins.b(to), &serr)));
            UPDRAFT_COMPARE(std::string(updraft::test::readAll(twins.b(to))), want);

            if (op != "copyFile")
            {
                UPDRAFT_COMPARE(twins.stdTree(), before);
            }

            return;
        }

        if (op == "copyFile" && !QFileInfo(twins.a(from)).isFile())
        {
            const QStringList before = twins.stdTree();

            REQUIRE(!Files::copyFile(twins.b(from), twins.b(to), &serr));
            UPDRAFT_COMPARE(twins.stdTree(),
                            before); // the Qt helpers had deleted what was there before they found nothing to copy
            return;
        }

        if ((op == "copyTree" || op == "moveTree") &&
            (QFileInfo(twins.a(from)).isSymLink() || QFileInfo(twins.a(from)).isDir()) &&
            linkCopied(twins, op, from, to))
        {
            return;
        }

        const QByteArray data = "new contents\n";
        const QString sum =
            QString::fromLatin1(QCryptographicHash::hash("hello\n", QCryptographicHash::Sha256).toHex());
        if (op == "copyFile")
        {
            q = reference::copyFile(twins.a(from), twins.a(to), &qerr);
            s = Files::copyFile(twins.b(from), twins.b(to), &serr);
        }
        else if (op == "copyTree")
        {
            q = reference::copyTree(twins.a(from), twins.a(to), &qerr);
            s = Files::copyTree(twins.b(from), twins.b(to), &serr);
        }
        else if (op == "moveTree")
        {
            q = reference::moveTree(twins.a(from), twins.a(to), &qerr);
            s = Files::moveTree(twins.b(from), twins.b(to), &serr);
        }
        else if (op == "removeTree")
        {
            q = reference::removeTree(twins.a(from), &qerr);
            s = Files::removeTree(twins.b(from), &serr);
        }
        else if (op == "removeFileOrLink")
        {
            q = reference::removeFileOrLink(twins.a(from));
            s = Files::removeFileOrLink(twins.b(from));
        }
        else if (op == "writeFile")
        {
            q = reference::writeFile(twins.a(from), data, -1, &qerr);
            s = Files::writeFile(twins.b(from), data.toStdString(), -1, &serr);
        }
        else if (op == "writeFileKeep")
        {
            q = reference::writeFile(twins.a(from), data, 0751, &qerr);
            s = Files::writeFile(twins.b(from), data.toStdString(), 0751, &serr);
        }
        else if (op == "installFile")
        {
            q = reference::installFile(twins.a(from), twins.a(to), {}, -1, &qerr, {});
            s = Files::installFile(twins.b(from), twins.b(to), {}, -1, &serr);
        }
        else if (op == "installFileMode")
        {
            q = reference::installFile(twins.a(from), twins.a(to), sum, 0700, &qerr, {});
            s = Files::installFile(twins.b(from), twins.b(to), sum.toStdString(), 0700, &serr);
        }
        else if (op == "installFileBadSum")
        {
            q = reference::installFile(twins.a(from), twins.a(to), "00", -1, &qerr, {});
            s = Files::installFile(twins.b(from), twins.b(to), "00", -1, &serr);
        }
        else if (op == "ensureParent")
        {
            q = reference::ensureParent(twins.a(from) + "/x", &qerr);
            s = Files::ensureParent(twins.b(from) + "/x", &serr);
        }
        else if (op == "makeSymlink")
        {
            q = reference::makeSymlink(from, twins.a(to), &qerr);
            s = Files::makeSymlink(from.toStdString(), twins.b(to), &serr);
        }

        REQUIRE_MESSAGE(
            q == s,
            qPrintable(QString("qt %1 (%2), std %3 (%4)").arg(q).arg(qerr).arg(s).arg(QString::fromStdString(serr))));

        const QString differences = twins.differences();

        REQUIRE_MESSAGE(differences.isEmpty(), qPrintable(differences));
    }
};

UPDRAFT_DATA_CASE(TstUdsFiles, sameTreesAndResultsAsTheQtHelpers)
