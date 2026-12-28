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
    const QStringList texts = snapshot(m_a.path());
    const QStringList stringList = snapshot(m_b.path());

    if (texts == stringList)
    {
        return {};
    }

    QStringList otherTexts;

    for (const QString& l : texts)
    {
        if (!stringList.contains(l))
        {
            otherTexts << "qt only: " + l;
        }
    }

    for (const QString& l : stringList)
    {
        if (!texts.contains(l))
        {
            otherTexts << "std only: " + l;
        }
    }

    return otherTexts.join("\n");
}

void Twins::put(const QString& p, const QByteArray& data, int mode)
{
    QDir().mkpath(QFileInfo(p).path());

    QFile file(p);

    if (!file.open(QIODevice::WriteOnly))
    {
        qFatal("cannot build the test tree");
    }

    file.write(data);
    file.close();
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
        const QString next = it.next();
        struct stat st{};

        ::lstat(QFile::encodeName(next).constData(), &st);

        QString line = next.mid(root.size()) + QStringLiteral(" mode=%1").arg(st.st_mode & 07777, 0, 8);

        if (S_ISLNK(st.st_mode))
        {
            line += " -> " + QFile::symLinkTarget(next).mid(QFileInfo(root).canonicalFilePath().size());
        }
        else if (S_ISREG(st.st_mode))
        {
            QFile file(next);
            if (file.open(QIODevice::ReadOnly))
            {
                line += " " + QString::fromLatin1(file.readAll().toHex());
            }
        }

        out << line;
    }

    out.sort();
    return out;
}
