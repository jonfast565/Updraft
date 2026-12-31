// The activation server's licenses.json: what the Qt version wrote still loads, and saving it gives the same document.
#include "../../apps/updraft-activation-server/LicenseBook.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"

#include <string>

class TstLicenseBook
{
public:
    void datesAreReal()
    {
        REQUIRE(LicenseBook::isDate("2028-02-29"));

        for (const char* bad :
             { "2027-02-29", "2027-13-01", "2027-1-01", "27-01-01", "2027-01-01T00:00", "", "abcd-ef-gh" })
        {
            REQUIRE_MESSAGE(!LicenseBook::isDate(bad), bad);
        }

        REQUIRE(LicenseBook::isDate(LicenseBook::today()));
    }

    void aBookIsWrittenAsItWasRead()
    {
        const std::string text = R"({
    "keys": [
        {
            "activations": [
                {
                    "machine": "m1",
                    "platform": "macos-arm64",
                    "product": "acme",
                    "version": "1.0.0",
                    "when": "2026-03-29T01:30:00Z"
                }
            ],
            "edition": "pro",
            "expires": "2027-01-31",
            "key": "AAAA-1111",
            "product": "acme",
            "revoked": false,
            "seats": 2,
            "values": {
                "TIER": "gold"
            }
        },
        {
            "activations": [],
            "edition": "standard",
            "expires": "",
            "key": "BBBB-2222",
            "product": "",
            "revoked": true,
            "seats": 1,
            "values": {}
        }
    ]
}
)";
        updraft::test::TempDir dir;
        const std::string file = dir.filePath("licenses.json");
        std::string err;

        REQUIRE(updraft::base::Fs::writeFileAtomic(file, text, &err));

        LicenseBook book;

        REQUIRE_MESSAGE(book.load(file, &err), err);
        UPDRAFT_COMPARE(book.keys.size(), std::size_t(2));

        const LicenseKey& key = book.keys.at("AAAA-1111");

        UPDRAFT_COMPARE(key.seats, 2);
        UPDRAFT_COMPARE(key.values["TIER"].asString(), std::string("gold"));
        UPDRAFT_COMPARE(key.activations.size(), std::size_t(1));
        REQUIRE((key.activations[0].when.has_value() && book.keys.at("BBBB-2222").revoked));
        REQUIRE(book.save(dir.filePath("again.json")));
        UPDRAFT_COMPARE(updraft::base::Fs::readFile(dir.filePath("again.json"), 1 << 20).value_or(""), text);
    }

    void aDamagedBookIsRefused()
    {
        updraft::test::TempDir dir;
        LicenseBook book;
        std::string err;

        REQUIRE((book.load(dir.filePath("none.json"), &err) && book.keys.empty())); // no file is an empty book
        REQUIRE(updraft::base::Fs::writeFileAtomic(dir.filePath("bad.json"), "[1", &err));
        REQUIRE((!book.load(dir.filePath("bad.json"), &err) && !err.empty()));

        // odd numbers of seats, and a date that is none
        REQUIRE(updraft::base::Fs::writeFileAtomic(
            dir.filePath("odd.json"), R"({"keys":[{"key":"A","seats":1.5,"expires":"soon"},{"seats":3}]})", &err));
        REQUIRE(book.load(dir.filePath("odd.json"), &err));
        UPDRAFT_COMPARE(book.keys.size(), std::size_t(1));
        REQUIRE((book.keys.at("A").seats == 1 && book.keys.at("A").expires.empty()));
    }
};

UPDRAFT_CASE(TstLicenseBook, datesAreReal)
UPDRAFT_CASE(TstLicenseBook, aBookIsWrittenAsItWasRead)
UPDRAFT_CASE(TstLicenseBook, aDamagedBookIsRefused)
