// +--------------------------------------------------------------------------------------------------+
// | File:        Trees.h                                                                             |
// | Description: Folder trees written once per distinct content.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Corpus.h"
#include "updraft/base/Json.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>

#include <map>

namespace updraft::test::corpus
{

using base::Json;

// Folder trees written once per distinct content.
class Trees
{
public:
    explicit Trees(const Corpus& c)
        : m_corpus(c)
    {}

    // A folder holding `tree`, or a path that does not exist when the original folder did not.
    QString make(const Json& tree, bool existed)
    {
        if (!existed)
        {
            return m_tmp.filePath(QStringLiteral("missing"));
        }

        const std::string key = tree.dump();

        if (const auto it = m_made.find(key); it != m_made.end())
        {
            return it->second;
        }

        const QString dir = m_tmp.filePath(QString::number(m_made.size()));

        QDir().mkpath(dir);

        for (const Json& e : tree.array())
        {
            const QString path = dir + u'/' + QString::fromStdString(e["path"].asString());

            if (e["dir"].asBool())
            {
                QDir().mkpath(path);
                continue;
            }

            QDir().mkpath(QFileInfo(path).path());

            if (e.contains("link"))
            {
                QFile::link(linkTarget(e), path);
                continue;
            }

            QFile file(path);

            const std::string& data = m_corpus.blobs.at(e["blob"].asString());
            if (file.open(QIODevice::WriteOnly))
            {
                file.write(data.data(), qint64(data.size()));
            }

            file.close();

            if (e["exec"].asBool())
            {
                file.setPermissions(file.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup |
                                    QFileDevice::ExeOther);
            }
        }

        return m_made[key] = dir;
    }

private:
    // The recorded target, or a stand-in of the same kind when it is not there any more.
    QString linkTarget(const Json& e)
    {
        const QString target = QString::fromStdString(e["link"].asString());
        if (QFileInfo(target).isAbsolute() && QFileInfo::exists(target))
        {
            return target;
        }

        const QString standIn = m_tmp.filePath(QStringLiteral("link-target-%1").arg(m_standIns++));

        if (e["linkToDir"].asBool())
        {
            QDir().mkpath(standIn);
        }
        else
        {
            QFile file(standIn);

            (void)file.open(QIODevice::WriteOnly);
        } // a missing stand-in shows up as a mismatch

        return standIn;
    }

    const Corpus& m_corpus;
    int m_standIns = 0;
    QTemporaryDir m_tmp;
    std::map<std::string, QString> m_made;
};

} // namespace updraft::test::corpus
