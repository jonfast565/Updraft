#include "updraft/core/QtJson.h"

#include <QJsonDocument>
#include <QtTest>

using updraft::QtJson;

class TstQtJson : public QObject {
    Q_OBJECT
private slots:
    void roundTripsBetweenQtAndStd()
    {
        const QByteArray text = R"({"a":[1,2.5,"x",null,true,{"k":"v"}],"b":{"c":false},"s":"café"})";
        const auto j = QtJson::parse(text);
        QVERIFY(j);
        const QJsonValue q = QtJson::toQt(*j);
        QCOMPARE(q, QJsonValue(QJsonDocument::fromJson(text).object()));
        QCOMPARE(QtJson::fromQt(q), *j);
    }
    void parseReportsWhy()
    {
        QString why;
        QVERIFY(!QtJson::parse("{\"a\":", &why));
        QVERIFY(!why.isEmpty());
    }
};

QTEST_APPLESS_MAIN(TstQtJson)
#include "tst_qtjson.moc"
