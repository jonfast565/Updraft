// The activation server's licenses.json: what the Qt version wrote still loads, and saving it gives the same document.
#include "../../../apps/updraft-activation-server/LicenseBook.h"
#include "../../../apps/updraft-activation-server/LicenseKey.h"
#include "support/Test.h"

#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtCore>
#include <QByteArray>
#include <QObject>
#include <QString>

class TstLicenseBook : public QObject
{
    // As the Qt server saved it: QJsonDocument::toJson (4-space indent, sorted keys) of {"keys": [keyJson...]}.
    static QByteArray qtFile()
    {
        const QByteArray compact =
            R"({"keys":[{"activations":[{"machine":"m1","platform":"macos-arm64","product":"acme","version":"1.0.0","when":"2026-03-29T01:30:00Z"}],"edition":"pro","expires":"2027-01-31","key":"AAAA-1111","product":"acme","revoked":false,"seats":2,"values":{"TIER":"gold"}},{"activations":[],"edition":"standard","expires":"","key":"BBBB-2222","product":"","revoked":true,"seats":1,"values":{}}]})";

        return QJsonDocument::fromJson(compact).toJson();
    }

public:
    void readsAndWritesTheQtFormat()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("licenses.json"));
        QFile file(path);

        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(qtFile());
        file.close();

        LicenseBook book;
        std::string err;

        REQUIRE_MESSAGE(book.load(path.toStdString(), &err), err.c_str());
        UPDRAFT_COMPARE(book.keys.size(), std::size_t(2));

        const LicenseKey& key = book.keys.at("AAAA-1111");

        UPDRAFT_COMPARE(key.seats, 2);
        UPDRAFT_COMPARE(key.expires, std::string("2027-01-31"));
        UPDRAFT_COMPARE(key.values["TIER"].asString(), std::string("gold"));
        UPDRAFT_COMPARE(key.activations.size(), std::size_t(1));
        REQUIRE(key.activations[0].when.has_value());
        REQUIRE(book.keys.at("BBBB-2222").revoked);

        const QString again = dir.filePath(QStringLiteral("again.json"));

        REQUIRE(book.save(again.toStdString()));

        QFile currentFile(again);

        REQUIRE(currentFile.open(QIODevice::ReadOnly));

        // the same document; only whitespace may differ (empty [] and {} stay on one line, Qt split them)
        const QByteArray mine = currentFile.readAll();

        UPDRAFT_COMPARE(QJsonDocument::fromJson(mine), QJsonDocument::fromJson(qtFile()));
        UPDRAFT_COMPARE(QByteArray(mine).replace("[]", "[\n            ]").replace("{}", "{\n            }"), qtFile());
    }
};

UPDRAFT_CASE(TstLicenseBook, readsAndWritesTheQtFormat)
