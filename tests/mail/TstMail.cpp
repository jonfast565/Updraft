// Mail as it is written and as it is handed over: nothing from a machine becomes a header, and neither the password nor
// the mail goes to a server that does not encrypt.
#include "support/MailSink.h"
#include "support/Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/mail/Smtp.h"
#include "updraft/model/MailAddress.h"

using namespace updraft;
using base::Text;
using mail::Message;
using mail::Smtp;

class TstMail
{
public:
    static Message message()
    {
        Message currentMessage;
        currentMessage.from = "updraft@example.com";
        currentMessage.to = { "ann@example.com", "bo@example.org" };
        currentMessage.subject = "Updraft: test";
        currentMessage.text = "One\n.\nTwo\n";
        currentMessage.id = "<1@example.com>";
        currentMessage.date = *base::Time::parseIso("2026-12-25T09:05:03Z");

        return currentMessage;
    }

    void addresses()
    {
        for (const char* good : { "a@b", "first.last+tag@mail.example.com", "o'neil@example.com" })
        {
            REQUIRE_MESSAGE(MailAddress::valid(good), good);
        }

        for (const char* bad :
        {
            "", "a", "@b", "a@", "a b@c", "a@b c", "a@b\r\nRCPT TO:<x@y>", "<a@b>", "a@b@c", ".a@b", "a@-b", "a@b..c",
            "a,b@c", "a@b.", "\"a\"@b"
        })
        {
            REQUIRE_MESSAGE(!MailAddress::valid(bad), bad);
        }

        REQUIRE(MailAddress::hostProblem("smtp.example.com").empty());

        for (const char* bad : { "", "smtp.example.com:25", "smtp/x", "-x", "a b", "user@host" })
        {
            REQUIRE_MESSAGE(!MailAddress::hostProblem(bad).empty(), bad);
        }
    }

    void nothingBecomesAHeader()
    {
        UPDRAFT_COMPARE(Message::header("Lobby\r\nBcc: all@example.com"), std::string("Lobby  Bcc: all@example.com"));

        const std::string word = Message::header("Büro 4");

        UPDRAFT_COMPARE(word, std::string("=?UTF-8?B?QsO8cm8gNA==?="));

        std::string longName;

        for (int i = 0; i < 100; ++i)
        {
            longName += "\xf0\x9f\x96\xa5"; // four bytes each
        }

        std::string back;

        for (std::string part : Text::split(Text::replaceAll(Message::header(longName), "\r\n ", "\n"), '\n'))
        {
            REQUIRE(part.size() <= 75);

            const auto raw = base::Crypto::fromBase64Up(part.substr(10, part.size() - 12), 100);

            REQUIRE(raw);
            REQUIRE(Text::fromUtf16(Text::toUtf16(*raw)) == *raw); // no word ends within a character
            back += *raw;
        }

        UPDRAFT_COMPARE(back, longName);
        REQUIRE(Message::header("=?UTF-8?B?QQ==?=") != "=?UTF-8?B?QQ==?="); // it says what the machine said
        UPDRAFT_COMPARE(Message::dateHeader(message().date), std::string("Fri, 25 Dec 2026 09:05:03 +0000"));
    }

    void isTaken()
    {
        test::MailSink sink;
        Message currentMessage = message();
        currentMessage.subject = "Updraft: Büro\nX-Bad: 1";
        const std::string why = Smtp::send(
            { "127.0.0.1", sink.port(), Smtp::Security::None, {}, {}, {}, std::chrono::seconds(10) }, currentMessage);

        REQUIRE_MESSAGE(why.empty(), why.c_str());
        UPDRAFT_COMPARE(sink.mails().size(), std::size_t(1));

        const auto got = sink.mails()[0];

        UPDRAFT_COMPARE(got.to, (std::vector<std::string>{ "<ann@example.com>", "<bo@example.org>" }));
        REQUIRE_MESSAGE(Text::contains(got.data, "Date: Fri, 25 Dec 2026"), got.data.c_str());
        REQUIRE(Text::contains(got.data, "Message-ID: <1@example.com>"));
        REQUIRE(Text::contains(got.data, "Auto-Submitted: auto-generated"));
        REQUIRE(Text::contains(got.data, "charset=utf-8"));
        REQUIRE(!Text::contains(got.data, "\nX-Bad"));
        UPDRAFT_COMPARE(got.text(), currentMessage.text);
    }

    void neverWithoutEncryptionElsewhere()
    {
        REQUIRE(Text::contains(
            Smtp::send({ "smtp.example.com", 25, Smtp::Security::None, {}, {}, {}, std::chrono::seconds(1) },
                       message()),
            "only to this computer"));

        test::MailSink sink; // offers no STARTTLS
        const std::string why = Smtp::send(
        {
            "127.0.0.1",
            sink.port(),
            Smtp::Security::StartTls,
            "ann",
            "SECRET-PASSWORD",
            {},
            std::chrono::seconds(10)
        },
                                           message());

        REQUIRE_MESSAGE(Text::contains(why, "encryption"), why.c_str());
        REQUIRE(sink.mails().empty());

        for (const std::string& secret :
        {
            std::string("SECRET"), base::Crypto::toBase64("SECRET-PASSWORD"), std::string("AUTH"),
            std::string("MAIL FROM")
        })
        {
            REQUIRE(!Text::contains(sink.talk(), secret));
        }
    }

    void saysWhyNot()
    {
        test::MailSink sink;

        sink.set(test::MailSink::Mood::RefusesReceivers);

        const Smtp::Server here
        {
            "127.0.0.1",
            sink.port(),
            Smtp::Security::None,
            {},
            {},
            {},
            std::chrono::seconds(10)
        };

        REQUIRE(Text::contains(Smtp::send(here, message()), "550"));
        sink.set(test::MailSink::Mood::Silent);

        auto brief = here;
        brief.timeout = std::chrono::milliseconds(400);

        REQUIRE(Text::contains(Smtp::send(brief, message()), "too long"));

        const auto start = std::chrono::steady_clock::now();

        const auto body = [&]
        {
            return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(200);
        };

        REQUIRE(!Smtp::send(here, message(), body).empty());
        REQUIRE(std::chrono::steady_clock::now() - start <
                std::chrono::seconds(5)); // a server that ends does not wait for it

        Message bad = message();
        bad.to = { "a@b\r\nDATA" };

        REQUIRE(!Smtp::send(here, bad).empty());
    }
};

UPDRAFT_CASE(TstMail, addresses)
UPDRAFT_CASE(TstMail, nothingBecomesAHeader)
UPDRAFT_CASE(TstMail, isTaken)
UPDRAFT_CASE(TstMail, neverWithoutEncryptionElsewhere)
UPDRAFT_CASE(TstMail, saysWhyNot)
