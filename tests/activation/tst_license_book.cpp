// The activation server's licenses.json: what the Qt version wrote still loads, and saving it gives the same document.
#include "LicenseBook.h"

#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

class TstLicenseBook : public QObject {
    Q_OBJECT
    // As the Qt server saved it: QJsonDocument::toJson (4-space indent, sorted keys) of {"keys": [keyJson...]}.
    static QByteArray qtFile()
    {
        const QByteArray compact = R"({"keys":[{"activations":[{"machine":"m1","platform":"macos-arm64","product":"acme","version":"1.0.0","when":"2026-03-29T01:30:00Z"}],"edition":"pro","expires":"2027-01-31","key":"AAAA-1111","product":"acme","revoked":false,"seats":2,"values":{"TIER":"gold"}},{"activations":[],"edition":"standard","expires":"","key":"BBBB-2222","product":"","revoked":true,"seats":1,"values":{}}]})";
        return QJsonDocument::fromJson(compact).toJson();
    }

private slots:
    void readsAndWritesTheQtFormat()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("licenses.json"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(qtFile());
        f.close();
        LicenseBook book;
        std::string err;
        QVERIFY2(book.load(path.toStdString(), &err), err.c_str());
        QCOMPARE(book.keys.size(), std::size_t(2));
        const LicenseKey &a = book.keys.at("AAAA-1111");
        QCOMPARE(a.seats, 2);
        QCOMPARE(a.expires, std::string("2027-01-31"));
        QCOMPARE(a.values["TIER"].asString(), std::string("gold"));
        QCOMPARE(a.activations.size(), std::size_t(1));
        QVERIFY(a.activations[0].when.has_value());
        QVERIFY(book.keys.at("BBBB-2222").revoked);
        const QString again = dir.filePath(QStringLiteral("again.json"));
        QVERIFY(book.save(again.toStdString()));
        QFile g(again);
        QVERIFY(g.open(QIODevice::ReadOnly));
        // the same document; only whitespace may differ (empty [] and {} stay on one line, Qt split them)
        const QByteArray mine = g.readAll();
        QCOMPARE(QJsonDocument::fromJson(mine), QJsonDocument::fromJson(qtFile()));
        QCOMPARE(QByteArray(mine).replace("[]", "[\n            ]").replace("{}", "{\n            }"), qtFile());
    }

    void datesAreReal()
    {
        QVERIFY(LicenseBook::isDate("2028-02-29"));
        for (const char *bad : {"2027-02-29", "2027-13-01", "2027-1-01", "27-01-01", "2027-01-01T00:00", "", "abcd-ef-gh"})
            QVERIFY2(!LicenseBook::isDate(bad), bad);
        QVERIFY(LicenseBook::isDate(LicenseBook::today()));
    }
};

QTEST_GUILESS_MAIN(TstLicenseBook)
#include "tst_license_book.moc"
