#include "FileRegistry.h"
#include "RegValue.h"
#include "support/Test.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegistryStore.h"

#include <QMap>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtCore>
#include <QObject>
#include <QStringList>

namespace reference
{

// The Qt file registry the std one replaced, kept to compare against on random operation sequences.
using RegTree = QMap<QString, QMap<QString, RegValue>>;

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

} // namespace reference

using updraft::uds::RegTree;
using updraft::uds::Registry;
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

}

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
            QString part = parts[rng.bounded(2)];

            for (int i = int(rng.bounded(3)); i > 0; --i)
            {
                part += "\\" + parts[2 + rng.bounded(parts.size() - 2)];
            }

            return part;
        };

        for (int run = 0; run < 40; ++run)
        {
            QTemporaryDir qdir;
            QTemporaryDir sdir;
            reference::FileRegistry registry(qdir.path());
            std::string err;
            auto currentRegistry = Registry::open(sdir.path().toStdString(), &err);

            REQUIRE_MESSAGE(currentRegistry, err.c_str());

            for (int step = 0; step < 200; ++step)
            {
                const QString text = key();
                const QString name = names[rng.bounded(names.size())];

                const QString data = QString::number(rng.bounded(1000)) + (rng.bounded(2) ? "é\n" : "");
                QString qerr;
                switch (rng.bounded(8))
                {
                case 0:
                case 1:
                case 2:
                    REQUIRE(registry.set(text, name, { "sz", data }, &qerr) ==
                            currentRegistry->set(text.toStdString(), name.toStdString(), { "sz", data.toStdString() },
                                                 &err));
                    break;
                case 3:
                    REQUIRE(registry.removeValue(text, name, &qerr) ==
                            currentRegistry->removeValue(text.toStdString(), name.toStdString(), &err));
                    break;
                case 4:
                    REQUIRE(registry.removeTree(text, &qerr) == currentRegistry->removeTree(text.toStdString(), &err));
                    break;
                case 5:
                    UPDRAFT_COMPARE(registry.removeKeyIfEmpty(text),
                                    currentRegistry->removeKeyIfEmpty(text.toStdString()));
                    break;
                case 6:
                {
                    const reference::RegTree snap = registry.snapshot(text);

                    REQUIRE(fromQt(snap) == currentRegistry->snapshot(text.toStdString()));
                    registry.restoreTree(snap, &qerr);
                    currentRegistry->restoreTree(fromQt(snap), &err);
                    break;
                }
                default:
                    break;
                }

                reference::RegValue qv;
                RegValue sv;
                const bool qh = registry.get(text, name, &qv);
                const bool sh = currentRegistry->get(text.toStdString(), name.toStdString(), &sv);

                UPDRAFT_COMPARE(sh, qh);

                if (qh)
                {
                    UPDRAFT_COMPARE(QString::fromStdString(sv.data), qv.data);
                }

                UPDRAFT_COMPARE(currentRegistry->keyExists(text.toStdString()), registry.keyExists(text));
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
            reference::FileRegistry registry(dir.path());
            QString err;

            registry.set("HKCU\\Software\\Ünï", "Näme", { "expand", "%HOME%\\x" }, &err);
            registry.set("HKLM\\Software\\Empty", "", { "dword", "1" }, &err);
            registry.removeValue("HKLM\\Software\\Empty", "", &err); // leaves an empty key behind
        }

        std::string err;
        auto registry = Registry::open(dir.path().toStdString(), &err);

        REQUIRE_MESSAGE(registry, err.c_str());

        RegValue value;

        REQUIRE(registry->get("HKCU\\SOFTWARE\\ÜNÏ", "NÄME", &value));
        UPDRAFT_COMPARE(value, (RegValue
        {
            "expand",
            "%HOME%\\x"
        }));
        REQUIRE(registry->keyExists("hklm\\software\\empty"));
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
