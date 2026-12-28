// What a computer says about itself: cut and cleaned on the way out, checked whole on the way in.
#include "support/Test.h"
#include "updraft/model/ComputerDetails.h"

#include <random>

using updraft::ComputerDetails;
using updraft::base::Json;

class TstComputerDetails
{
public:
    void goesThereAndBack()
    {
        ComputerDetails details;
        details.name = "front-desk";
        details.serial = "C02X\nY";
        details.user = std::string(300, 'u');
        details.addresses = { "192.0.2.7", "nonsense" };
        details.macs = { "aa:bb:cc:dd:ee:ff" };
        const Json json = details.toJson();
        const auto back = ComputerDetails::read(json);

        REQUIRE_MESSAGE(back, json.dump());
        UPDRAFT_COMPARE(back->serial, std::string("C02X Y"));
        REQUIRE(
            (back->user.size() <= ComputerDetails::kMaxText && back->addresses.size() == 1 && !json.contains("model")));
        REQUIRE(*ComputerDetails::read(back->toJson()) == *back);
    }

    void refusesWhatIsNotRight()
    {
        for (const char* bad :
             {
                 R"([])", R"({"name":5})", R"({"name":"a\nb"})", R"({"shoe":"44"})", R"({"addresses":"192.0.2.7"})",
                 R"({"addresses":["192.0.2.700"]})", R"({"addresses":["::1"]})", R"({"macs":["AA:bb:cc:dd:ee:ff"]})",
                 R"({"macs":["aa:bb:cc:dd:ee"]})", R"({"macs":[1]})"
             })
        {
            REQUIRE_MESSAGE(!ComputerDetails::read(*Json::parse(bad)), bad);
        }

        REQUIRE(ComputerDetails::read(*Json::parse("{}")));

        Json many = Json::Array{};

        for (std::size_t i = 0; i <= ComputerDetails::kMaxList; ++i)
        {
            many.push("192.0.2.7");
        }

        REQUIRE(!ComputerDetails::read(Json().set("addresses", many)));
    }

    void knowsAMissingSerialNumber()
    {
        for (const char* none : { "", "To Be Filled By O.E.M.", "Default string", "0", "000-000", "None" })
        {
            UPDRAFT_COMPARE(ComputerDetails::serialNumber(none), std::string());
        }

        UPDRAFT_COMPARE(ComputerDetails::serialNumber(" 5CG1234XYZ "), std::string("5CG1234XYZ"));
    }

    // Whatever comes is refused, or can be sent on as it is.
    void takesAnything()
    {
        std::mt19937 random(7);
        const std::string start =
            R"({"name":"pc","serial":"X1","addresses":["192.0.2.7"],"macs":["aa:bb:cc:dd:ee:ff"]})";
        for (int i = 0; i < 20000; ++i)
        {
            std::string text = start;

            for (int n = int(random() % 4) + 1; n > 0; --n)
            {
                text[random() % text.size()] = char(random() % 256);
            }

            const auto parsed = Json::parse(text);
            const auto details = parsed ? ComputerDetails::read(*parsed) : std::nullopt;
            if (details)
            {
                REQUIRE_MESSAGE(ComputerDetails::read(details->toJson()) == details, text);
            }
        }
    }
};

UPDRAFT_CASE(TstComputerDetails, goesThereAndBack)
UPDRAFT_CASE(TstComputerDetails, refusesWhatIsNotRight)
UPDRAFT_CASE(TstComputerDetails, knowsAMissingSerialNumber)
UPDRAFT_CASE(TstComputerDetails, takesAnything)
