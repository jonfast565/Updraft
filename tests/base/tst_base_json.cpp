#include "updraft/base/Json.h"
#include "../fuzz/FuzzSupport.h"

#include <QJsonDocument>
#include "Test.h"
#include <QtCore>

using updraft::base::Json;

// JSON documents like the records the platform ops write. None holds an empty array or object, which Qt wrote over two lines.
static std::vector<const char *> recordDocs()
{
    return {
        "{\"name\":\"acme-web\",\"program\":\"/opt/acme/bin/web\",\"port\":8080,\"proto\":\"tcp\",\"os\":\"linux\"}",
        "{\"name\":\"t\",\"command\":\"C:\\\\x\\\\y.exe\",\"args\":\"--a \\\"b\\\"\",\"user\":true,\"at\":\"03:00\"}",
        "{\"c\":[1,2.5,-3,null,false,\"\\u00e9\\u0001\"],\"d\":{\"e\":{\"f\":[{\"g\":1}]}},\"h\":\"\"}",
    };
}

class TstBaseJson : public QObject {

    static std::optional<Json> parse(const char *s, std::string *err = nullptr) { return Json::parse(s, err); }

public:
    // Record files the ops write: dump(4) plus a newline is QJsonDocument's indented form.
    void indentedDumpMatchesQt()
    {
        using updraft::base::Json;
        for (const char *text : recordDocs()) {
            const auto j = Json::parse(text);
            REQUIRE(j);
            const QByteArray qt = QJsonDocument::fromJson(text).toJson(QJsonDocument::Indented);
            UPDRAFT_COMPARE(QByteArray::fromStdString(j->dump(4) + "\n"), qt);
        }
    }

    void parsesEveryType()
    {
        const auto j = parse(R"({"s":"hi","n":-12.5e1,"b":true,"z":null,"a":[1,2,{"k":[]}],"o":{}})");
        REQUIRE((j && j->isObject()));
        UPDRAFT_COMPARE((*j)["s"].asString(), std::string("hi"));
        UPDRAFT_COMPARE((*j)["n"].asNumber(), -125.0);
        REQUIRE((*j)["b"].asBool());
        REQUIRE(((*j)["z"].isNull() && j->contains("z")));
        UPDRAFT_COMPARE((*j)["a"].size(), std::size_t(3));
        UPDRAFT_COMPARE((*j)["a"][std::size_t(1)].asInt(), std::int64_t(2));
        REQUIRE((*j)["a"][std::size_t(2)]["k"].isArray());
        REQUIRE(((*j)["o"].isObject() && (*j)["o"].size() == 0));
    }
    void absentOrWrongTypeIsHarmless()
    {
        const Json j = *parse(R"({"n":1})");
        REQUIRE(j["missing"].isNull());
        REQUIRE(j["n"]["deeper"].isNull());
        UPDRAFT_COMPARE(j["n"].asString(), std::string());
        UPDRAFT_COMPARE(j["n"].asBool(true), true);
        UPDRAFT_COMPARE(j["missing"].asInt(7), std::int64_t(7));
        REQUIRE(j["n"][std::size_t(0)].isNull());
        UPDRAFT_COMPARE(Json(1e30).asInt(5), std::int64_t(5));
    }
    void rejectsMalformed()
    {
        for (const char *s : {"", " ", "{", "[1,]", "{\"a\":1,}", "{'a':1}", "{\"a\" 1}", "[1 2]", "01", "1.", ".5", "-", "+1", "1e", "0x10", "NaN",
                              "Infinity", "tru", "nul", "\"abc", "\"a\nb\"", "\"\\x\"", "\"\\u12\"", "\"\\ud800\"", "\"\\udc00\"", "\"\\ud800\\u0041\"",
                              "[] []", "{\"a\":1}{", "\xEF\xBB\xBF{}", "\"\xC0\xAF\"", "\"\xED\xA0\x80\"", "\"\xF5\x80\x80\x80\"", "\"\xE2\x82\"", "1e999", "{1:2}"}) {
            std::string err;
            REQUIRE_MESSAGE(!parse(s, &err), s);
            REQUIRE_MESSAGE(!err.empty(), s);
        }
    }
    void errorNamesTheOffset()
    {
        std::string err;
        REQUIRE(!parse("[1, ?]", &err));
        REQUIRE_MESSAGE(err.find("byte 4") != std::string::npos, err.c_str());
    }
    void unicodeAndEscapes()
    {
        const Json j = *parse("\"a\\u00e9\\u20ac\\ud83d\\ude00\\n\\t\\\"\\\\\\/\"");   // a, e-acute, euro, emoji (surrogate pair), \n \t \" \\ \/
        UPDRAFT_COMPARE(j.asString(), std::string("a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\n\t\"\\/"));
        UPDRAFT_COMPARE(parse("\"\xC3\xA9\xF0\x9F\x98\x80\"")->asString(), std::string("\xC3\xA9\xF0\x9F\x98\x80"));
        UPDRAFT_COMPARE(Json(std::string("a\x01\"b\\")).dump(), std::string("\"a\\u0001\\\"b\\\\\""));
    }
    void depthIsBounded()
    {
        const std::string deep(300, '[');
        REQUIRE(!Json::parse(deep + std::string(300, ']')));
        Json::ParseOptions opt;
        opt.maxDepth = 400;
        REQUIRE(Json::parse(deep + std::string(300, ']'), nullptr, opt));
        REQUIRE(!Json::parse(std::string(100000, '['), nullptr, opt));   // no stack overflow either
    }
    void duplicateKeys()
    {
        std::string err;
        REQUIRE(!parse(R"({"a":1,"a":2})", &err));
        REQUIRE(err.find("duplicate") != std::string::npos);
        Json::ParseOptions lax;
        lax.rejectDuplicateKeys = false;
        UPDRAFT_COMPARE((*Json::parse(R"({"a":1,"a":2})", nullptr, lax))["a"].asInt(), std::int64_t(2));
    }
    void dumpIsCompactSortedAndStable()
    {
        const Json j = *parse(R"( { "b" : [1, 2.5, "x"], "a" : {"z":null,"y":false}, "c": 1e2 } )");
        UPDRAFT_COMPARE(j.dump(), std::string(R"({"a":{"y":false,"z":null},"b":[1,2.5,"x"],"c":100})"));
        UPDRAFT_COMPARE(j.dump(2), std::string("{\n  \"a\": {\n    \"y\": false,\n    \"z\": null\n  },\n  \"b\": [\n    1,\n    2.5,\n    \"x\"\n  ],\n  \"c\": 100\n}"));
        UPDRAFT_COMPARE(Json(Json::Array{}).dump(2), std::string("[]"));
        UPDRAFT_COMPARE(Json(0.1).dump(), std::string("0.1"));
        UPDRAFT_COMPARE(Json(std::int64_t(1) << 40).dump(), std::string("1099511627776"));
        UPDRAFT_COMPARE(Json(std::nan("")).dump(), std::string("null"));
        UPDRAFT_COMPARE(*parse(j.dump(2).c_str()), j);
    }
    // Stored records once written by QJsonDocument (Compact) are written the same way now: a vendor installer record,
    // with a path, a URL, non-ASCII text, escapes and a size beyond 32 bits. (Integers beyond 2^53 differ: Qt keeps
    // them exact, numbers here are doubles; no stored record holds one.)
    void compactDumpMatchesQt()
    {
        const char *docs[] = {
            "{\"file\":\"/var/lib/updraft/cache/acme-2.0.0.pkg\",\"installer\":{\"args\":[\"/S\",\"--dir=C:\\\\Program Files\\\\Acme\"],\"license\":{\"name\":\"EULA \\\"Pro\\\"\",\"text_url\":\"https://acme.example/eula?v=2&x=y\"},\"type\":\"pkg\"},\"sha256\":\"ab12\",\"size\":5368709120,\"version\":\"2.0.0\"}",
            "{\"name\":\"caf\\u00e9 \\u2014 \\ud83d\\ude00\",\"tab\":\"a\\tb\",\"nl\":\"x\\ny\",\"ctl\":\"\\u0001\\u001f\",\"slash\":\"a/b\",\"neg\":-0.5,\"big\":1e21,\"tiny\":1e-7}",
            "{\"empty\":{},\"list\":[],\"null\":null,\"t\":true}",
        };
        for (const char *d : docs) {
            const auto j = parse(d);
            REQUIRE_MESSAGE(j, d);
            const QByteArray qt = QJsonDocument::fromJson(d).toJson(QJsonDocument::Compact);
            UPDRAFT_COMPARE(QByteArray::fromStdString(j->dump()), qt);
        }
    }
    void building()
    {
        Json j;
        j.set("name", "x").set("n", 3).set("flag", true);
        Json list;
        list.push(1).push("two");
        j.set("list", list);
        UPDRAFT_COMPARE(j.dump(), std::string(R"({"flag":true,"list":[1,"two"],"n":3,"name":"x"})"));
        Json num(5);
        num.set("k", 1);   // a non-container ignores set()
        REQUIRE(num.isNumber());
    }
    void mutatedDocumentsNeverCrashAndRoundTrip()
    {
        QRandomGenerator rng(20261218);
        const QByteArray seeds[] = {kManifest, kExternalManifest, kPolicy, kConfig};
        int accepted = 0;
        for (int i = 0; i < kTextIters * 2; ++i) {
            const QByteArray in = mutate(rng, seeds[i % 4]);
            const auto j = Json::parse(std::string_view(in.constData(), size_t(in.size())));
            if (!j) continue;
            ++accepted;
            // anything we accept, Qt accepts too (we are strictly stricter) ...
            REQUIRE_MESSAGE((QJsonDocument::fromJson(in).isObject() || !j->isObject()), in.constData());
            // ... and our own output parses back to the same value
            const auto again = Json::parse(j->dump());
            REQUIRE_MESSAGE((again && *again == *j), in.constData());
            UPDRAFT_COMPARE(again->dump(), j->dump());
        }
        REQUIRE(accepted > 100);   // the mutations keep a healthy share valid, so the checks above ran
    }
};

UPDRAFT_CASE(TstBaseJson, indentedDumpMatchesQt)
UPDRAFT_CASE(TstBaseJson, parsesEveryType)
UPDRAFT_CASE(TstBaseJson, absentOrWrongTypeIsHarmless)
UPDRAFT_CASE(TstBaseJson, rejectsMalformed)
UPDRAFT_CASE(TstBaseJson, errorNamesTheOffset)
UPDRAFT_CASE(TstBaseJson, unicodeAndEscapes)
UPDRAFT_CASE(TstBaseJson, depthIsBounded)
UPDRAFT_CASE(TstBaseJson, duplicateKeys)
UPDRAFT_CASE(TstBaseJson, dumpIsCompactSortedAndStable)
UPDRAFT_CASE(TstBaseJson, compactDumpMatchesQt)
UPDRAFT_CASE(TstBaseJson, building)
UPDRAFT_CASE(TstBaseJson, mutatedDocumentsNeverCrashAndRoundTrip)
