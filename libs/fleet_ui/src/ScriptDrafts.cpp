#include "updraft/fleet_ui/ScriptDrafts.h"

#include "updraft/base/Fs.h"
#include "updraft/fleet_ui/ScriptDraft.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace updraft::fleet_ui
{

using base::Fs;

namespace
{

constexpr std::size_t kMaxFile = 4 * 1024 * 1024;

}

ScriptDrafts::ScriptDrafts(const QString& dir)
    : m_dir(dir)
{}

ScriptDrafts::~ScriptDrafts() = default;

bool ScriptDrafts::own(const QString& id)
{
    auto lock = std::make_unique<QLockFile>(m_dir + u'/' + id + QStringLiteral(".lock"));

    lock->setStaleLockTime(0); // stale only when its program is gone, however long it has been open

    if (!lock->tryLock(0))
    {
        return false;
    }

    m_lock = std::move(lock);
    m_id = id;
    return true;
}

bool ScriptDrafts::save(const ScriptDraft& d)
{
    if (m_dir.isEmpty())
    {
        return false;
    }

    if (!Fs::makeDirs(m_dir.toStdString()))
    {
        return false;
    }

    QFile::setPermissions(m_dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

    if (m_id.isEmpty() && !own(QUuid::createUuid().toString(QUuid::Id128)))
    {
        return false;
    }

    const QJsonObject object
    {
        {
            "format",
            1
        },
        {
            "text",
            d.text
        },
        {
            "interpreter",
            d.interpreter
        },
        {
            "path",
            d.path
        },
        {
            "crlf",
            d.crlf
        },
        {
            "bom",
            d.bom
        }
    };

    return Fs::writeFileAtomic(file(m_id).toStdString(),
                               QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString(), Fs::Access::Private);
}

void ScriptDrafts::discard()
{
    if (m_id.isEmpty())
    {
        return;
    }

    QFile::remove(file(m_id));
    m_lock.reset();
    m_id.clear();
}

std::optional<ScriptDraft> ScriptDrafts::read(const QString& path)
{
    const auto bytes = Fs::readFile(path.toStdString(), kMaxFile);
    const QJsonObject document =
        bytes ? QJsonDocument::fromJson(QByteArray::fromStdString(*bytes)).object() : QJsonObject();

    if (document.value(u"format").toInt() != 1 || !document.value(u"text").isString())
    {
        return std::nullopt;
    }

    return ScriptDraft
    {
        document.value(u"text").toString(),
        document.value(u"interpreter").toString(),
        document.value(u"path").toString(),
        document.value(u"crlf").toBool(),
        document.value(u"bom").toBool()
    };
}

std::optional<ScriptDraft> ScriptDrafts::recover()
{
    if (m_dir.isEmpty() || !m_id.isEmpty())
    {
        return std::nullopt;
    }

    for (const QFileInfo& f : QDir(m_dir).entryInfoList({ QStringLiteral("*.draft") }, QDir::Files, QDir::Time))
    {
        if (!own(f.completeBaseName()))
        {
            continue; // its editor is still open
        }

        if (auto content = read(f.filePath()))
        {
            return content;
        }

        discard(); // not one of ours, or cut short: nothing to get back
    }

    return std::nullopt;
}

QStringList ScriptDrafts::recent() const
{
    QStringList out;
    const auto bytes =
        m_dir.isEmpty() ? std::nullopt : Fs::readFile((m_dir + QStringLiteral("/recent.json")).toStdString(), kMaxFile);

    if (!bytes)
    {
        return out;
    }

    for (const QJsonValue& v : QJsonDocument::fromJson(QByteArray::fromStdString(*bytes)).array())
    {
        if (v.isString() && out.size() < kMaxRecent)
        {
            out << v.toString();
        }
    }

    return out;
}

void ScriptDrafts::addRecent(const QString& path)
{
    if (m_dir.isEmpty() || !Fs::makeDirs(m_dir.toStdString()))
    {
        return;
    }

    QStringList all = recent();

    all.removeAll(path);
    all.prepend(path);
    Fs::writeFileAtomic((m_dir + QStringLiteral("/recent.json")).toStdString(),
                        QJsonDocument(QJsonArray::fromStringList(all.mid(0, kMaxRecent))).toJson().toStdString(),
                        Fs::Access::Private);
}

} // namespace updraft::fleet_ui
