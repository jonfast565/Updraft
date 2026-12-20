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
namespace reference {
} // namespace reference

using updraft::uds::RegTree;
using updraft::uds::Registry;
using updraft::uds::RegistryStore;
using updraft::uds::RegValue;

namespace {


} // namespace

class TstUdsRegistry : public QObject {
public:


    void refusesADamagedFile()
    {
        QTemporaryDir dir;
        for (const QByteArray &bad : {QByteArray("{not json"), QByteArray("[1,2]"), QByteArray(R"({"hkcu\\x": {"n": {"t": 1, "v": "a"}}})")}) {
            QFile f(dir.filePath("registry.json"));
            REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(bad);
            f.close();
            std::string err;
            REQUIRE(!Registry::open(dir.path().toStdString(), &err));
            REQUIRE(!err.empty());
            QFile check(dir.filePath("registry.json"));
            REQUIRE(check.open(QIODevice::ReadOnly));
            UPDRAFT_COMPARE(check.readAll(), bad);   // left as it was
        }
    }


    void undoRecordsRoundTrip()
    {
        RegTree t{{"hkcu\\software\\a", {{"n", {"sz", "1"}}, {"", {"multi", "a\nb"}}}}, {"hkcu\\software\\a\\b", {}}};
        RegTree back;
        REQUIRE(Registry::treeFromJson(Registry::treeUndo("/r", t)["tree"], &back));
        REQUIRE(back == t);
        REQUIRE(!Registry::treeFromJson(updraft::base::Json("x"), &back));
    }
};

UPDRAFT_CASE(TstUdsRegistry, refusesADamagedFile)
UPDRAFT_CASE(TstUdsRegistry, undoRecordsRoundTrip)
