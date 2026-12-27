#include "Twins.h"

#include "support/TestUtil.h"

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
#include <QString>
#include <QStringList>

namespace reference
{

using namespace updraft;

} // namespace reference

QString Twins::differences() const
{
    const QStringList x = snapshot(m_a.path());
    const QStringList y = snapshot(m_b.path());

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

void Twins::put(const QString& p, const QByteArray& data, int mode)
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

void Twins::build(const QString& r)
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

QStringList Twins::snapshot(const QString& root)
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
