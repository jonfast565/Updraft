#include "../fuzz/FuzzSupport.h"
#include "support/Random.h"
#include "support/Test.h"
#include "updraft/base/Json.h"

#include <cstddef>
#include <string>

using updraft::base::Json;

class TstBaseJson
{
    static std::optional<Json> parse(const char* s, std::string* err = nullptr) { return Json::parse(s, err); }

public:
    void parsesEveryType()
    {
        const auto parsed = parse(R"({"s":"hi","n":-12.5e1,"b":true,"z":null,"a":[1,2,{"k":[]}],"o":{}})");

        REQUIRE((parsed && parsed->isObject()));
        UPDRAFT_COMPARE((*parsed)["s"].asString(), std::string("hi"));
        UPDRAFT_COMPARE((*parsed)["n"].asNumber(), -125.0);
        REQUIRE((*parsed)["b"].asBool());
        REQUIRE(((*parsed)["z"].isNull() && parsed->contains("z")));
        UPDRAFT_COMPARE((*parsed)["a"].size(), std::size_t(3));
        UPDRAFT_COMPARE((*parsed)["a"][std::size_t(1)].asInt(), std::int64_t(2));
        REQUIRE((*parsed)["a"][std::size_t(2)]["k"].isArray());
        REQUIRE(((*parsed)["o"].isObject() && (*parsed)["o"].size() == 0));
    }

    void absentOrWrongTypeIsHarmless()
    {
        const Json parsed = *parse(R"({"n":1})");

        REQUIRE(parsed["missing"].isNull());
        REQUIRE(parsed["n"]["deeper"].isNull());
        UPDRAFT_COMPARE(parsed["n"].asString(), std::string());
        UPDRAFT_COMPARE(parsed["n"].asBool(true), true);
        UPDRAFT_COMPARE(parsed["missing"].asInt(7), std::int64_t(7));
        REQUIRE(parsed["n"][std::size_t(0)].isNull());
        UPDRAFT_COMPARE(Json(1e30).asInt(5), std::int64_t(5));
    }

    void refusesMalformed()
    {
        for (const char* s :
        {
            "", " ", "{", "[1,]", "{\"a\":1,}", "{'a':1}", "{\"a\" 1}", "[1 2]", "01", "1.", ".5", "-", "+1", "1e",
            "0x10", "NaN", "Infinity", "tru", "nul", "\"abc", "\"a\nb\"", "\"\\x\"", "\"\\u12\"", "\"\\ud800\"",
            "\"\\udc00\"", "\"\\ud800\\u0041\"", "[] []", "{\"a\":1}{", "\xEF\xBB\xBF{}", "\"\xC0\xAF\"",
            "\"\xED\xA0\x80\"", "\"\xF5\x80\x80\x80\"", "\"\xE2\x82\"", "1e999", "{1:2}"
        })
        {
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
        const Json parsed = *parse(
            // a, e-acute, euro, emoji (surrogate pair), \n \t \" \\ \/
            "\"a\\u00e9\\u20ac\\ud83d\\ude00\\n\\t\\\"\\\\\\/\"");

        UPDRAFT_COMPARE(parsed.asString(), std::string("a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\n\t\"\\/"));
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
        REQUIRE(!Json::parse(std::string(100000, '['), nullptr, opt)); // no stack overflow either
    }

    void duplicateKeys()
    {
        std::string err;

        REQUIRE(!parse(R"({"a":1,"a":2})", &err));
        REQUIRE(err.find("duplicate") != std::string::npos);

        Json::ParseOptions lax;
        lax.refuseDuplicateKeys = false;

        UPDRAFT_COMPARE((*Json::parse(R"({"a":1,"a":2})", nullptr, lax))["a"].asInt(), std::int64_t(2));
    }

    void dumpIsCompactSortedAndStable()
    {
        const Json parsed = *parse(R"( { "b" : [1, 2.5, "x"], "a" : {"z":null,"y":false}, "c": 1e2 } )");

        UPDRAFT_COMPARE(parsed.dump(), std::string(R"({"a":{"y":false,"z":null},"b":[1,2.5,"x"],"c":100})"));
        UPDRAFT_COMPARE(
            parsed.dump(2),
            std::string(
                "{\n  \"a\": {\n    \"y\": false,\n    \"z\": null\n  },\n  \"b\": [\n    1,\n    2.5,\n    \"x\"\n  ],\n  \"c\": 100\n}"));
        UPDRAFT_COMPARE(Json(Json::Array{}).dump(2), std::string("[]"));
        UPDRAFT_COMPARE(Json(0.1).dump(), std::string("0.1"));
        UPDRAFT_COMPARE(Json(std::int64_t(1) << 40).dump(), std::string("1099511627776"));
        UPDRAFT_COMPARE(Json(std::nan("")).dump(), std::string("null"));
        UPDRAFT_COMPARE(*parse(parsed.dump(2).c_str()), parsed);
    }

    // Compared after the statement, when the value it came from is gone.
    void partsOfATemporaryLiveOn()
    {
        const auto make = []
        {
            return *Json::parse(
                R"({"list":["a long enough text to be on the heap","b"],"in":{"name":"another text that is on the heap"}})");
        };

        std::string all;

        for (const Json& one : make()["list"].array())
        {
            all += one.asString() + ",";
        }

        for (const auto& [key, value] : make()["in"].object())
        {
            all += key + "=" + value.asString();
        }

        const std::string& name = make()["in"]["name"].asString();

        UPDRAFT_COMPARE(
            all + name,
            std::string(
                "a long enough text to be on the heap,b,name=another text that is on the heapanother text that is on the heap"));
        UPDRAFT_COMPARE(Json().array().size() + Json(1).object().size() + Json(1).asString().size(), std::size_t(0));
    }

    void building()
    {
        Json json;

        json.set("name", "x").set("n", 3).set("flag", true);

        Json list;

        list.push(1).push("two");
        json.set("list", list);
        UPDRAFT_COMPARE(json.dump(), std::string(R"({"flag":true,"list":[1,"two"],"n":3,"name":"x"})"));

        Json num(5);

        num.set("k", 1); // a non-container ignores set()
        REQUIRE(num.isNumber());
    }

    void indentedDump()
    {
        const auto parsed = Json::parse(R"({"d":{"e":[{"g":1}]},"c":[1,2.5,-3,null,false,"\u00e9\u0001"],"h":""})");

        REQUIRE(parsed);
        UPDRAFT_COMPARE(parsed->dump(4), std::string(R"({
    "c": [
        1,
        2.5,
        -3,
        null,
        false,
        "é\u0001"
    ],
    "d": {
        "e": [
            {
                "g": 1
            }
        ]
    },
    "h": ""
})"));
        UPDRAFT_COMPARE(Json(nullptr).dump(), std::string("null"));
    }

    // Records on people's disks: their bytes stay the same.
    void compactDump()
    {
        for (
            const char* text :
            {
                R"({"ctl":"\u0001\u001f","neg":-1.5,"nl":"x\ny","path":"C:\\Program Files\\Acme","q":"\"","slash":"a/b","tab":"a\tb"})",
                R"({"empty":{},"list":[],"null":null,"size":123456789012,"t":true})", R"({"name":"café — 😀"})"
            })
        {
            const auto parsed = Json::parse(text);

            REQUIRE_MESSAGE(parsed, text);
            UPDRAFT_COMPARE(parsed->dump(), std::string(text));
        }
    }

    void damagedDocumentsRoundTripOrAreRefused()
    {
        const std::string seed =
            R"({"a":[1,2.5,{"b":"c\n\u00e9"}],"d":{"e":null,"f":true},"g":-1e3,"h":"\ud83d\ude00"})";
        updraft::test::Random random(20261218);
        int accepted = 0;

        for (int i = 0; i < 20000; ++i)
        {
            std::string text = seed;

            for (int n = random.bounded(3); n >= 0; --n)
            {
                const auto at = std::size_t(random.bounded(int(text.size())));

                random.bounded(2) ? text.erase(at, 1) : text.insert(at, 1, "{}[]\",:0e\\ u"[random.bounded(12)]);
            }

            const auto parsed = Json::parse(text);

            if (!parsed)
            {
                continue;
            }

            const auto again = Json::parse(parsed->dump());

            ++accepted;
            REQUIRE_MESSAGE((again && *again == *parsed), text);
        }

        REQUIRE(accepted > 100);
    }
};

UPDRAFT_CASE(TstBaseJson, parsesEveryType)
UPDRAFT_CASE(TstBaseJson, absentOrWrongTypeIsHarmless)
UPDRAFT_CASE(TstBaseJson, refusesMalformed)
UPDRAFT_CASE(TstBaseJson, errorNamesTheOffset)
UPDRAFT_CASE(TstBaseJson, unicodeAndEscapes)
UPDRAFT_CASE(TstBaseJson, depthIsBounded)
UPDRAFT_CASE(TstBaseJson, duplicateKeys)
UPDRAFT_CASE(TstBaseJson, dumpIsCompactSortedAndStable)
UPDRAFT_CASE(TstBaseJson, partsOfATemporaryLiveOn)
UPDRAFT_CASE(TstBaseJson, building)
UPDRAFT_CASE(TstBaseJson, indentedDump)
UPDRAFT_CASE(TstBaseJson, compactDump)
UPDRAFT_CASE(TstBaseJson, damagedDocumentsRoundTripOrAreRefused)
