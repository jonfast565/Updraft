#include "support/Test.h"
#include "updraft/qt_convert/QtJson.h"

#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QtCore>
#include <QDir>
#include <QObject>
#include <QString>
#include <QStringList>

using updraft::QtJson;

class TstQtJson : public QObject
{
public:
    void roundTripsBetweenQtAndStd()
    {
        const QByteArray text = R"({"a":[1,2.5,"x",null,true,{"k":"v"}],"b":{"c":false},"s":"café"})";
        const auto json = QtJson::parse(text);

        REQUIRE(json);

        const QJsonValue object = QtJson::toQt(*json);

        UPDRAFT_COMPARE(object, QJsonValue(QJsonDocument::fromJson(text).object()));
        UPDRAFT_COMPARE(QtJson::fromQt(object), *json);
    }

    // Switching parsers must not change what any document we ship or test means: every JSON file in the repository
    // and every JSON object written as a raw string in a test parses to the same value with Qt and with base::Json.
    void everyFixtureParsesTheSameAsWithQt()
    {
        int checked = 0;
        QStringList differ;

        auto check = [&](const QByteArray& text, const QString& where)
        {
            QJsonParseError err;
            const QJsonDocument qt = QJsonDocument::fromJson(text, &err);

            if (err.error != QJsonParseError::NoError)
            {
                return; // a deliberately broken fixture
            }

            QString why;
            const auto ours = QtJson::parse(text, &why);

            ++checked;

            if (!ours)
            {
                differ << where + ": " + why;
            }
            else if (*ours != QtJson::fromQt(qt.isObject() ? QJsonValue(qt.object()) : QJsonValue(qt.array())))
            {
                differ << where + ": different value";
            }
        };

        const QString root = QStringLiteral(UPDRAFT_SOURCE_DIR);
        static const QRegularExpression raw(QStringLiteral(R"re(R"\((\{.*?\})\)")re"),
                                            QRegularExpression::DotMatchesEverythingOption);
        for (const QString& dir : { QStringLiteral("examples"), QStringLiteral("tests"), QStringLiteral("docs") })
        {
            QDirIterator it(root + '/' + dir, { "*.json", "*.cpp", "*.h" }, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
            {
                QFile file(it.next());

                REQUIRE(file.open(QIODevice::ReadOnly));

                const QByteArray body = file.readAll();
                const QString rel = file.fileName().mid(root.size() + 1);

                if (rel == u"tests/base/TstBaseJson.cpp")
                {
                    continue; // the parser's own tests reject on purpose
                }

                if (rel.endsWith(".json"))
                {
                    check(body, rel);
                    continue;
                }

                for (auto m = raw.globalMatch(QString::fromUtf8(body)); m.hasNext();)
                {
                    check(m.next().captured(1).toUtf8(), rel);
                }
            }
        }

        qInfo("%d fixtures checked", checked);
        REQUIRE_MESSAGE(differ.isEmpty(), qPrintable(differ.join('\n')));
        REQUIRE_MESSAGE(checked > 50, qPrintable(QString::number(checked)));
    }

    void parseReportsWhy()
    {
        QString why;

        REQUIRE(!QtJson::parse("{\"a\":", &why));
        REQUIRE(!why.isEmpty());
    }
};

UPDRAFT_CASE(TstQtJson, roundTripsBetweenQtAndStd)
UPDRAFT_CASE(TstQtJson, everyFixtureParsesTheSameAsWithQt)
UPDRAFT_CASE(TstQtJson, parseReportsWhy)
