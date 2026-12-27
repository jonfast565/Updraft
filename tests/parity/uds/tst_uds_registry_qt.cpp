#include "updraft/uds/Registry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

// The Qt file registry the std one replaced, kept to compare against on random operation sequences.
namespace reference
{

struct RegValue
{
    QString type = QStringLiteral("sz");
    QString data;
};

using RegTree = QMap<QString, QMap<QString, RegValue>>;

struct RegistryStore
{
    virtual ~RegistryStore() = default;
    virtual bool get(const QString& key, const QString& name, RegValue* out) = 0;
    virtual bool set(const QString& key, const QString& name, const RegValue& v, QString* err) = 0;
    virtual bool removeValue(const QString& key, const QString& name, QString* err) = 0;
    virtual bool keyExists(const QString& key) = 0;
    virtual RegTree snapshot(const QString& key) = 0;
    virtual bool removeTree(const QString& key, QString* err) = 0;
    virtual bool restoreTree(const RegTree& tree, QString* err) = 0;
    virtual bool removeKeyIfEmpty(const QString& key) = 0;
};

QString makeRegKey(const QString& hiveIn, const QString& subkey)
{
    const QString hive = hiveIn.toUpper();

    static const QStringList ok{ "HKLM", "HKCU", "HKCR" };
    if (!ok.contains(hive))
    {
        return {};
    }

    QString sub = subkey;
    sub.replace(u'/', u'\\');

    while (sub.startsWith(u'\\'))
    {
        sub.remove(0, 1);
    }

    while (sub.endsWith(u'\\'))
    {
        sub.chop(1);
    }

    if (sub.contains(u'\n') || sub.contains(u'\0') || sub.contains(u"\\\\"))
    {
        return {};
    }

    return sub.isEmpty() ? hive : hive + u'\\' + sub;
}

class FileRegistry : public RegistryStore
{
public:
    explicit FileRegistry(QString root)
        : m_path(root + QStringLiteral("/registry.json"))
    {
        load();
    }

    bool get(const QString& key, const QString& name, RegValue* out) override
    {
        const auto k = m_tree.constFind(key.toLower());

        if (k == m_tree.cend())
        {
            return false;
        }

        const auto v = k->constFind(name.toLower());

        if (v == k->cend())
        {
            return false;
        }

        if (out)
        {
            *out = *v;
        }

        return true;
    }

    bool set(const QString& key, const QString& name, const RegValue& v, QString* err) override
    {
        m_tree[key.toLower()][name.toLower()] = v;
        return save(err);
    }

    bool removeValue(const QString& key, const QString& name, QString* err) override
    {
        const auto k = m_tree.find(key.toLower());
        if (k != m_tree.end())
        {
            k->remove(name.toLower());
        }

        return save(err);
    }

    bool keyExists(const QString& key) override
    {
        const QString p = key.toLower();
        for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
        {
            if (it.key() == p || it.key().startsWith(p + u'\\'))
            {
                return true;
            }
        }

        return false;
    }

    RegTree snapshot(const QString& key) override
    {
        RegTree out;

        const QString p = key.toLower();
        for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
        {
            if (it.key() == p || it.key().startsWith(p + u'\\'))
            {
                out.insert(it.key(), it.value());
            }
        }

        return out;
    }

    bool removeTree(const QString& key, QString* err) override
    {
        const QString p = key.toLower();
        for (auto it = m_tree.begin(); it != m_tree.end();)
        {
            if (it.key() == p || it.key().startsWith(p + u'\\'))
            {
                it = m_tree.erase(it);
            }
            else
            {
                ++it;
            }
        }

        return save(err);
    }

    bool restoreTree(const RegTree& tree, QString* err) override
    {
        for (auto it = tree.cbegin(); it != tree.cend(); ++it)
        {
            m_tree[it.key()] = it.value();
        }

        return save(err);
    }

    bool removeKeyIfEmpty(const QString& key) override
    {
        const QString p = key.toLower();

        for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
        {
            if (it.key().startsWith(p + u'\\') || (it.key() == p && !it->isEmpty()))
            {
                return false;
            }
        }

        m_tree.remove(p);
        return save(nullptr);
    }

private:
    void load()
    {
        QFile f(m_path);

        if (!f.open(QIODevice::ReadOnly))
        {
            return;
        }

        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        for (auto k = o.begin(); k != o.end(); ++k)
        {
            const QJsonObject vals = k->toObject();

            for (auto v = vals.begin(); v != vals.end(); ++v)
            {
                m_tree[k.key()][v.key()] = { v->toObject().value("t").toString(), v->toObject().value("v").toString() };
            }

            if (vals.isEmpty())
            {
                m_tree[k.key()];
            }
        }
    }

    bool save(QString* err)
    {
        QJsonObject o;

        for (auto k = m_tree.cbegin(); k != m_tree.cend(); ++k)
        {
            QJsonObject vals;

            for (auto v = k->cbegin(); v != k->cend(); ++v)
            {
                vals[v.key()] = QJsonObject
                {
                    {
                        "t",
                        v->type
                    },
                    {
                        "v",
                        v->data
                    }
                };
            }

            o[k.key()] = vals;
        }

        QDir().mkpath(QFileInfo(m_path).absolutePath());
        QSaveFile f(m_path);

        if (!f.open(QIODevice::WriteOnly))
        {
            if (err)
            {
                *err = f.errorString();
            }

            return false;
        }

        f.write(QJsonDocument(o).toJson());

        if (!f.commit())
        {
            if (err)
            {
                *err = f.errorString();
            }

            return false;
        }

        return true;
    }

    QString m_path;
    RegTree m_tree;
};

} // namespace reference

using updraft::uds::RegTree;
using updraft::uds::Registry;
using updraft::uds::RegistryStore;
using updraft::uds::RegValue;

namespace
{

RegTree fromQt(const reference::RegTree& t)
{
    RegTree out;

    for (auto k = t.cbegin(); k != t.cend(); ++k)
    {
        auto& vals = out[k.key().toStdString()];
        for (auto v = k->cbegin(); v != k->cend(); ++v)
        {
            vals[v.key().toStdString()] = { v->type.toStdString(), v->data.toStdString() };
        }
    }

    return out;
}

} // namespace

class TstUdsRegistry : public QObject
{
public:
    void matchesTheQtStore()
    {
        const QStringList parts =
        {
            "HKCU\\Software", "HKLM\\SOFTWARE", "Acme", "ACME", "acme", "Ünïcode", "ÜNÏCODE", "İ", "Σ", "a b",
            "x\\y"
        };

        const QStringList names = { "", "Name", "NAME", "Path", "Ä", "ä", "İ" };
        QRandomGenerator rng(4242);
        const auto key = [&]
        {
            QString k = parts[rng.bounded(2)];

            for (int i = int(rng.bounded(3)); i > 0; --i)
            {
                k += "\\" + parts[2 + rng.bounded(parts.size() - 2)];
            }

            return k;
        };

        for (int run = 0; run < 40; ++run)
        {
            QTemporaryDir qdir, sdir;
            reference::FileRegistry q(qdir.path());
            std::string err;
            auto s = Registry::open(sdir.path().toStdString(), &err);
            REQUIRE_MESSAGE(s, err.c_str());

            for (int step = 0; step < 200; ++step)
            {
                const QString k = key(), n = names[rng.bounded(names.size())];

                const QString data = QString::number(rng.bounded(1000)) + (rng.bounded(2) ? "é\n" : "");
                QString qerr;
                switch (rng.bounded(8))
                {
                case 0:
                case 1:
                case 2:
                    REQUIRE(q.set(k, n, { "sz", data }, &qerr) ==
                            s->set(k.toStdString(), n.toStdString(), { "sz", data.toStdString() }, &err));
                    break;
                case 3:
                    REQUIRE(q.removeValue(k, n, &qerr) == s->removeValue(k.toStdString(), n.toStdString(), &err));
                    break;
                case 4:
                    REQUIRE(q.removeTree(k, &qerr) == s->removeTree(k.toStdString(), &err));
                    break;
                case 5:
                    UPDRAFT_COMPARE(q.removeKeyIfEmpty(k), s->removeKeyIfEmpty(k.toStdString()));
                    break;
                case 6:
                {
                    const reference::RegTree snap = q.snapshot(k);
                    REQUIRE(fromQt(snap) == s->snapshot(k.toStdString()));
                    q.restoreTree(snap, &qerr);
                    s->restoreTree(fromQt(snap), &err);
                    break;
                }
                default:
                    break;
                }

                reference::RegValue qv;
                RegValue sv;
                const bool qh = q.get(k, n, &qv), sh = s->get(k.toStdString(), n.toStdString(), &sv);
                UPDRAFT_COMPARE(sh, qh);

                if (qh)
                {
                    UPDRAFT_COMPARE(QString::fromStdString(sv.data), qv.data);
                }

                UPDRAFT_COMPARE(s->keyExists(k.toStdString()), q.keyExists(k));
            }

            // what was saved reads back the same
            auto again = Registry::open(sdir.path().toStdString(), &err);
            REQUIRE_MESSAGE(again, err.c_str());
            REQUIRE(again->snapshot("HKCU") == fromQt(reference::FileRegistry(qdir.path()).snapshot("HKCU")));
            REQUIRE(again->snapshot("HKLM") == fromQt(reference::FileRegistry(qdir.path()).snapshot("HKLM")));
        }
    }

    void readsTheFilesTheQtStoreWrote()
    {
        QTemporaryDir dir;

        {
            reference::FileRegistry q(dir.path());
            QString err;
            q.set("HKCU\\Software\\Ünï", "Näme", { "expand", "%HOME%\\x" }, &err);
            q.set("HKLM\\Software\\Empty", "", { "dword", "1" }, &err);
            q.removeValue("HKLM\\Software\\Empty", "", &err); // leaves an empty key behind
        }

        std::string err;
        auto s = Registry::open(dir.path().toStdString(), &err);
        REQUIRE_MESSAGE(s, err.c_str());
        RegValue v;
        REQUIRE(s->get("HKCU\\SOFTWARE\\ÜNÏ", "NÄME", &v));
        UPDRAFT_COMPARE(v, (RegValue
        {
            "expand",
            "%HOME%\\x"
        }));
        REQUIRE(s->keyExists("hklm\\software\\empty"));
    }

    void keysMatchTheQtCanonicalForm()
    {
        const QStringList hives = { "HKLM", "hkcu", "HkCr", "HKU", "", "HKLM2" };

        const QStringList subs =
        {
            "", "Software", "/Software/Acme/", "\\\\Software", "a\\\\b", "a/b\\c", "x\ny",
            QString("a") + QChar(0) + "b", "Ünï"
        };

        for (const QString& h : hives)
        {
            for (const QString& s : subs)
            {
                UPDRAFT_COMPARE(QString::fromStdString(Registry::key(h.toStdString(), s.toStdString())),
                                reference::makeRegKey(h, s));
            }
        }
    }
};

UPDRAFT_CASE(TstUdsRegistry, matchesTheQtStore)
UPDRAFT_CASE(TstUdsRegistry, readsTheFilesTheQtStoreWrote)
UPDRAFT_CASE(TstUdsRegistry, keysMatchTheQtCanonicalForm)
