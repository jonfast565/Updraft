#include "updraft/model/Manifest.h"
#include "updraft/base/Time.h"

#include <QJsonDocument>
#include "Test.h"
#include <QtCore>

using namespace updraft;

// Manifest parsing with the Qt error type these tests compare against.
static std::optional<Manifest> parseM(const QByteArray &json, QString *err = nullptr)
{
    std::string why;
    auto m = Manifest::fromJson(std::string_view(json.constData(), size_t(json.size())), &why);
    if (err) *err = QString::fromStdString(why);
    return m;
}

static const char *kSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

static QByteArray manifestJson(const QString &artifacts, const QString &extra = {})
{
    return QStringLiteral(R"({"product":"acme-app","version":"1.4.2","released":"2026-12-01T10:00:00Z",
        "min_agent":"1.0.0","notes_md":"Fixes","upgrade_from":">=1.0.0","downgrade_allowed":false%2,
        "artifacts":[%1]})").arg(artifacts, extra).toUtf8();
}

static QString artifact(const QString &platform, const QString &asset = {}, const QString &sha = kSha, int size = 123)
{
    return QStringLiteral(R"({"platform":"%1","asset":"%2","size":%3,"sha256":"%4"})")
        .arg(platform, asset.isEmpty() ? "acme-" + platform + ".upkg" : asset).arg(size).arg(sha);
}

// Test JSON is written with single quotes so it reads cleanly inside C++ strings.
static QString q(const char *text) { return QString::fromLatin1(text).replace(u'\'', u'"'); }

static QByteArray minimalManifest()
{
    return QByteArray("{\"product\":\"a\",\"version\":\"1.0.0\",\"artifacts\":[{\"platform\":\"macos-arm64\",\"asset\":\"a.upkg\",\"size\":1,\"sha256\":\"")
           + kSha + "\"}]}";
}

static QByteArray external(const QString &artifactFields, const QString &installer)
{
    return manifestJson(q("{'platform':'windows-x64',%1,'size':900,'sha256':'%2','installer':%3}").arg(artifactFields, kSha, installer));
}

class TstManifest : public QObject {
public:
    void parsesValid()
    {
        QString err;
        const auto m = parseM(manifestJson(artifact("windows-x64") + "," + artifact("macos-arm64")), &err);
        REQUIRE_MESSAGE(m, qPrintable(err));
        UPDRAFT_COMPARE(m->product, std::string("acme-app"));
        UPDRAFT_COMPARE(m->version.toString(), std::string("1.4.2"));
        UPDRAFT_COMPARE(*m->released, *base::Time::parseIso("2026-12-01T10:00:00Z"));
        UPDRAFT_COMPARE(m->minAgent->toString(), std::string("1.0.0"));
        REQUIRE(!m->downgradeAllowed);
        REQUIRE(m->upgradeFrom.contains(*base::Version::parse("1.2.0")));
        REQUIRE(!m->upgradeFrom.contains(*base::Version::parse("0.9.0")));
        UPDRAFT_COMPARE(m->artifacts.size(), size_t(2));
        REQUIRE(m->artifactFor("macos-arm64"));
        REQUIRE(!m->artifactFor("linux-x64"));
    }

    // ---- vendor installers ----
    void vendorInstallersAreHostedOrPinned()
    {
        QString err;
        const auto hosted = parseM(external(q("'asset':'qt-setup.exe'"), q("{'type':'inno'}")), &err);
        REQUIRE_MESSAGE(hosted, qPrintable(err));
        REQUIRE(hosted->artifacts[0].external());
        UPDRAFT_COMPARE(hosted->artifacts[0].installer->type, InstallerSpec::Type::Inno);
        UPDRAFT_COMPARE(hosted->artifacts[0].installer->successCodes, std::vector<int>{0});
        UPDRAFT_COMPARE(hosted->artifacts[0].installer->timeoutMinutes, 60);

        const auto pinned = parseM(external(q("'url':'https://download.qt.io/official_releases/online_installers/qt-online-installer.exe'"), q("{'type':'qtifw','args':['--accept-licenses','--root','{root}'],'root':'C:/Qt'}")), &err);
        REQUIRE_MESSAGE(pinned, qPrintable(err));
        REQUIRE(pinned->artifacts[0].asset.empty());
        UPDRAFT_COMPARE(pinned->artifacts[0].installer->args, (std::vector<std::string>{"--accept-licenses", "--root", "{root}"}));

        const auto msi = parseM(external(q("'asset':'a.msi'"), q("{'type':'msi'}")), &err);
        UPDRAFT_COMPARE(msi->artifacts[0].installer->rebootCodes, (std::vector<int>{3010, 1641}));   // msiexec's own restart codes
    }

    void vendorInstallerDescriptionsAreStrict()
    {
        const QList<QPair<QString, QString>> bad = {
            {q("'asset':'a.exe'"), q("{'type':'wizard'}")},                                                       // unknown type
            {q("'asset':'a.exe'"), q("{'type':'nsis','args':'/S'}")},                                          // a shell string, not a list
            {q("'asset':'a.exe'"), q("{'type':'nsis','args':['/S',3]}")},                                      // non-string argument
            {q("'asset':'a.exe'"), q("{'type':'nsis','args':['{evil}']}")},                                    // unknown placeholder
            {q("'asset':'a.msi'"), q("{'type':'msi','args':['/qn']}")},                                        // msi needs {file}
            {q("'asset':'a.exe'"), q("{'type':'nsis','success_codes':[]}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','success_codes':[0],'reboot_codes':[0]}")},               // both success and reboot
            {q("'asset':'a.exe'"), q("{'type':'nsis','success_codes':[-1]}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','attended':'yes'}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','uninstall':{}}")},                                  // needs the vendor's uninstaller
            {q("'asset':'a.exe'"), q("{'type':'nsis','uninstall':{'program':'../x'}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','uninstall':{'program':'/x','args':['{bogus}']}}")},
            {q("'asset':'a.exe'"), q("{'type':'msi','uninstall':{'program':'/x'}}")},
            {q("'asset':'a.exe'"), q("{'type':'msi','uninstall':{'args':['/x']}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','timeout_min':0}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','timeout_min':100000}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','root':'../etc'}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','signer':{}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','license':{'name':''}}")},
            {q("'asset':'a.exe'"), q("{'type':'nsis','license':{'name':'GPL','text_url':'http://x.org/l'}}")},  // plain http
            {q("'url':'http://vendor.example/a.exe'"), q("{'type':'nsis'}")},                                  // plain http
            {q("'url':'https://user:pw@vendor.example/a.exe'"), q("{'type':'nsis'}")},                         // credentials in the address
            {q("'url':'https://vendor.example/a.exe#frag'"), q("{'type':'nsis'}")},
            {q("'url':'file:///etc/passwd'"), q("{'type':'nsis'}")},
            {q("'asset':'a.exe','url':'https://vendor.example/a.exe'"), q("{'type':'nsis'}")},                // both
            {q("'asset':''"), q("{'type':'nsis'}")},                                                             // neither
        };
        for (const auto &[fields, installer] : bad) {
            QString err;
            REQUIRE_MESSAGE(!parseM(external(fields, installer), &err), qPrintable(fields + " " + installer));
            REQUIRE(!err.isEmpty());
        }
        // a package may not name a url, and a vendor installer has no deltas
        REQUIRE(!parseM(manifestJson(q("{'platform':'x','asset':'a.upkg','url':'https://v.example/a','size':1,'sha256':'") + QString(kSha) + q("'}"))));
        REQUIRE(!parseM(external(q("'asset':'a.exe','delta_from':[{'version':'1.0.0','asset':'d','size':1,'sha256':'") + QString(kSha) + q("'}]"), q("{'type':'nsis'}"))));
    }

    void installerSpecRoundTrips()
    {
        std::string err;
        const auto spec = InstallerSpec::fromJson(*base::Json::parse(q("{'type':'qtifw','args':['--root','{root}'],'success_codes':[0,1],'reboot_codes':[3010],'timeout_min':240,"
            "            'root':'/opt/Qt','uninstall':{'program':'{root}/MaintenanceTool','args':['purge','-c']},'signer':{'subject':'The Qt Company Ltd.','team_id':'X1'},'license':{'name':'LGPL-3.0','text_url':'https://www.gnu.org/licenses/lgpl-3.0.txt'}}").toStdString()), &err);
        REQUIRE_MESSAGE(spec, err.c_str());
        const auto again = InstallerSpec::fromJson(spec->toJson(), &err);
        REQUIRE_MESSAGE(again, err.c_str());
        UPDRAFT_COMPARE(again->toJson(), spec->toJson());
        UPDRAFT_COMPARE(again->signer->teamId, std::string("X1"));
        UPDRAFT_COMPARE(again->uninstall->program, std::string("{root}/MaintenanceTool"));
        UPDRAFT_COMPARE(again->uninstall->args, (std::vector<std::string>{"purge", "-c"}));
        UPDRAFT_COMPARE(again->license->name, std::string("LGPL-3.0"));
    }

    void downgradesAreOptIn()
    {
        const QByteArray minimal = minimalManifest();
        const auto m = parseM(minimal);
        REQUIRE(m);
        REQUIRE_MESSAGE(!m->downgradeAllowed, "a manifest that says nothing does not allow manual downgrades");
        REQUIRE_MESSAGE(m->undoAllowed, "a manifest that says nothing may be undone within the agent's window");
        QByteArray noUndo = minimal;
        noUndo.replace("{", "{\"undo_allowed\":false,");
        const auto n = parseM(noUndo);
        REQUIRE(n);
        REQUIRE(!n->undoAllowed);
    }

    void rejects_data()
    {
        ::updraft::test::Rows::column("json");
        ::updraft::test::Rows::newRow("not json") << static_cast<QByteArray>(QByteArray("{nope"));
        ::updraft::test::Rows::newRow("no artifacts") << static_cast<QByteArray>(manifestJson(""));
        ::updraft::test::Rows::newRow("bad sha") << static_cast<QByteArray>(manifestJson(artifact("linux-x64", {}, "xyz")));
        ::updraft::test::Rows::newRow("zero size") << static_cast<QByteArray>(manifestJson(artifact("linux-x64", {}, kSha, 0)));
        ::updraft::test::Rows::newRow("path traversal") << static_cast<QByteArray>(manifestJson(artifact("linux-x64", "../evil.upkg")));
        ::updraft::test::Rows::newRow("duplicate platform") << static_cast<QByteArray>(manifestJson(artifact("linux-x64") + "," + artifact("linux-x64")));
        ::updraft::test::Rows::newRow("bad version") << static_cast<QByteArray>(QByteArray(R"({"product":"a","version":"1.0","artifacts":[]})"));
        ::updraft::test::Rows::newRow("fractional size") << static_cast<QByteArray>(manifestJson(artifact("linux-x64").replace("\"size\":123", "\"size\":1.5")));
        ::updraft::test::Rows::newRow("bad released") << static_cast<QByteArray>(QByteArray(R"({"product":"a","version":"1.0.0","released":"December","artifacts":[]})"));
        ::updraft::test::Rows::newRow("bad range") << static_cast<QByteArray>(manifestJson(artifact("linux-x64"), R"(,"upgrade_from":">=x")"));
    }
    void rejects()
    {
        UPDRAFT_FETCH(QByteArray, json);
        QString err;
        REQUIRE(!parseM(json, &err));
        REQUIRE(!err.isEmpty());
    }
};

UPDRAFT_CASE(TstManifest, parsesValid)
UPDRAFT_CASE(TstManifest, vendorInstallersAreHostedOrPinned)
UPDRAFT_CASE(TstManifest, vendorInstallerDescriptionsAreStrict)
UPDRAFT_CASE(TstManifest, installerSpecRoundTrips)
UPDRAFT_CASE(TstManifest, downgradesAreOptIn)
UPDRAFT_DATA_CASE(TstManifest, rejects)
