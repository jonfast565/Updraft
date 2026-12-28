#include "../support/QtFuzzSupport.h"
#include "support/Test.h"
#include "updraft/base/Json.h"

#include <QJsonDocument>
#include <QtCore>
#include <QObject>

using updraft::base::Json;

// JSON documents like the records the platform ops write. None holds an empty array or object, which Qt wrote over two
// lines.
static std::vector<const char*> recordDocs()
{
    return
    {
        "{\"name\":\"acme-web\",\"program\":\"/opt/acme/bin/web\",\"port\":8080,\"proto\":\"tcp\",\"os\":\"linux\"}",
        "{\"name\":\"t\",\"command\":\"C:\\\\x\\\\y.exe\",\"args\":\"--a \\\"b\\\"\",\"user\":true,\"at\":\"03:00\"}",
        "{\"c\":[1,2.5,-3,null,false,\"\\u00e9\\u0001\"],\"d\":{\"e\":{\"f\":[{\"g\":1}]}},\"h\":\"\"}",
    };
}

class TstBaseJson : public QObject
{
    static std::optional<Json> parse(const char* s, std::string* err = nullptr) { return Json::parse(s, err); }

public:
    // Record files the ops write: dump(4) plus a newline is QJsonDocument's indented form.
    void indentedDumpMatchesQt()
    {
        using updraft::base::Json;

        for (const char* text : recordDocs())
        {
            const auto parsed = Json::parse(text);

            REQUIRE(parsed);

            const QByteArray qt = QJsonDocument::fromJson(text).toJson(QJsonDocument::Indented);

            UPDRAFT_COMPARE(QByteArray::fromStdString(parsed->dump(4) + "\n"), qt);
        }
    }

    // Stored records once written by QJsonDocument (Compact) are written the same way now: a vendor installer record,
    // with a path, a URL, non-ASCII text, escapes and a size beyond 32 bits. (Integers beyond 2^53 differ: Qt keeps
    // them exact, numbers here are doubles; no stored record holds one.)
    void compactDumpMatchesQt()
    {
        const char* docs[] =
        {
            "{\"file\":\"/var/lib/updraft/cache/acme-2.0.0.pkg\",\"installer\":{\"args\":[\"/S\",\"--dir=C:\\\\Program Files\\\\Acme\"],\"license\":{\"name\":\"EULA \\\"Pro\\\"\",\"text_url\":\"https://acme.example/eula?v=2&x=y\"},\"type\":\"pkg\"},\"sha256\":\"ab12\",\"size\":5368709120,\"version\":\"2.0.0\"}",
            "{\"name\":\"caf\\u00e9 \\u2014 \\ud83d\\ude00\",\"tab\":\"a\\tb\",\"nl\":\"x\\ny\",\"ctl\":\"\\u0001\\u001f\",\"slash\":\"a/b\",\"neg\":-0.5,\"big\":1e21,\"tiny\":1e-7}",
            "{\"empty\":{},\"list\":[],\"null\":null,\"t\":true}",
        };

        for (const char* d : docs)
        {
            const auto parsed = parse(d);

            REQUIRE_MESSAGE(parsed, d);

            const QByteArray qt = QJsonDocument::fromJson(d).toJson(QJsonDocument::Compact);

            UPDRAFT_COMPARE(QByteArray::fromStdString(parsed->dump()), qt);
        }
    }

    void mutatedDocumentsNeverCrashAndRoundTrip()
    {
        QRandomGenerator rng(20261218);
        const QByteArray seeds[] = { kManifest, kExternalManifest, kPolicy, kConfig };
        int accepted = 0;

        for (int i = 0; i < kTextIters * 2; ++i)
        {
            const QByteArray in = mutate(rng, seeds[i % 4]);
            const auto parsed = Json::parse(std::string_view(in.constData(), size_t(in.size())));

            if (!parsed)
            {
                continue;
            }

            ++accepted;

            // anything we accept, Qt accepts too (we are strictly stricter) ...
            REQUIRE_MESSAGE((QJsonDocument::fromJson(in).isObject() || !parsed->isObject()), in.constData());

            // ... and our own output parses back to the same value
            const auto again = Json::parse(parsed->dump());

            REQUIRE_MESSAGE((again && *again == *parsed), in.constData());
            UPDRAFT_COMPARE(again->dump(), parsed->dump());
        }

        REQUIRE(accepted > 100); // the mutations keep a healthy share valid, so the checks above ran
    }
};

UPDRAFT_CASE(TstBaseJson, indentedDumpMatchesQt)
UPDRAFT_CASE(TstBaseJson, compactDumpMatchesQt)
UPDRAFT_CASE(TstBaseJson, mutatedDocumentsNeverCrashAndRoundTrip)
