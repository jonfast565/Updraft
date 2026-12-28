#include "updraft/model/ComputerDetails.h"

#include "updraft/base/Text.h"
#include "updraft/model/MachineName.h"

#include <algorithm>

namespace updraft
{

using base::Json;

const ComputerDetails::Field ComputerDetails::kFields[7] =
{
    {
        "name",
        &ComputerDetails::name
    },
    {
        "maker",
        &ComputerDetails::maker
    },
    {
        "model",
        &ComputerDetails::model
    },
    {
        "serial",
        &ComputerDetails::serial
    },
    {
        "system",
        &ComputerDetails::system
    },
    {
        "processor",
        &ComputerDetails::processor
    },
    {
        "user",
        &ComputerDetails::user
    }
};

std::string ComputerDetails::tidy(std::string_view text)
{
    return MachineName::plain(base::Text::leftUtf16(std::string(text), kMaxText));
}

std::string ComputerDetails::serialNumber(std::string_view text)
{
    const std::string serial = tidy(text);

    const std::string low = base::Text::lower(serial);
    for (const char* none :
         {
             "to be filled by o.e.m.", "to be filled by o.e.m", "default string", "system serial number",
             "not specified", "not applicable", "none", "n/a", "unknown", "oem", "invalid", "empty"
         })
    {
        if (low == none)
        {
            return {};
        }
    }

    return serial.find_first_not_of("0- .") == std::string::npos ? std::string() : serial;
}

bool ComputerDetails::validAddress(std::string_view text)
{
    int dots = 0;
    int digits = 0;

    int value = 0;
    for (const char c : text)
    {
        if (c == '.' && (digits == 0 || ++dots > 3))
        {
            return false;
        }

        if (c == '.')
        {
            digits = value = 0;
            continue;
        }

        if (c < '0' || c > '9' || ++digits > 3 || (value = value * 10 + (c - '0')) > 255)
        {
            return false;
        }
    }

    return dots == 3 && digits > 0;
}

bool ComputerDetails::validMac(std::string_view text)
{
    if (text.size() != 17)
    {
        return false;
    }

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (i % 3 == 2 ? text[i] != ':' : !((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'a' && text[i] <= 'f')))
        {
            return false;
        }
    }

    return true;
}

Json ComputerDetails::toJson() const
{
    Json object = Json::Object{};

    for (const Field& f : kFields)
    {
        if (const std::string text = tidy(this->*f.text); !text.empty())
        {
            object.set(f.key, text);
        }
    }

    const auto list = [&object](const char* key, const std::vector<std::string>& all, bool (*valid)(std::string_view))
    {
        Json out = Json::Array{};

        for (const std::string& one : all)
        {
            if (valid(one) && out.size() < kMaxList)
            {
                out.push(one);
            }
        }

        if (out.size() > 0)
        {
            object.set(key, std::move(out));
        }
    };

    list("addresses", addresses, &validAddress);
    list("macs", macs, &validMac);
    return object;
}

bool ComputerDetails::readText(const Json& value, std::string* out)
{
    if (!value.isString() || tidy(value.asString()) != value.asString())
    {
        return false;
    }

    *out = value.asString();

    return true;
}

bool ComputerDetails::readList(const Json& value, bool (*valid)(std::string_view), std::vector<std::string>* out)
{
    if (!value.isArray() || value.size() > kMaxList)
    {
        return false;
    }

    for (const Json& one : value.array())
    {
        if (!one.isString() || !valid(one.asString()))
        {
            return false;
        }

        out->push_back(one.asString());
    }

    return true;
}

bool ComputerDetails::readMember(const std::string& key, const Json& value)
{
    const auto hasKey = [&](const Field& field)
    {
        return key == field.key;
    };

    const auto* field = std::find_if(std::begin(kFields), std::end(kFields), hasKey);
    if (field != std::end(kFields))
    {
        return readText(value, &(this->*field->text));
    }

    if (key == "macs")
    {
        return readList(value, &validMac, &macs);
    }

    return key == "addresses" && readList(value, &validAddress, &addresses);
}

std::optional<ComputerDetails> ComputerDetails::read(const Json& j)
{
    if (!j.isObject())
    {
        return std::nullopt;
    }

    ComputerDetails details;

    for (const auto& [key, value] : j.object())
    {
        if (!details.readMember(key, value))
        {
            return std::nullopt;
        }
    }

    return details;
}

} // namespace updraft
