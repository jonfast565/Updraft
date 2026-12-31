#include "ChangeField.h"

#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::publish
{

using base::Json;

bool ChangeField::fits(const Json& value) const
{
    constexpr std::size_t kLine = 500;

    const auto isText = [](const Json& one)
    {
        return one.isString();
    };

    switch (type)
    {
    case ChangeType::Text:
        return value.isString();
    case ChangeType::Line:
        return value.isString() && value.asString().size() <= kLine;
    case ChangeType::Signed:
        return value.isString() && value.asString().size() <= Signatures::kMaxBytes;
    case ChangeType::Number:
        return value.integer().has_value();
    case ChangeType::Flag:
        return value.isBool();
    case ChangeType::Object:
        return value.isObject();
    case ChangeType::List:
        return value.isArray() && std::ranges::all_of(value.array(), isText);
    }

    return false;
}

std::string ChangeField::problem(const Json& change, const std::string& kind, const std::vector<ChangeField>& fields)
{
    for (const ChangeField& f : fields)
    {
        const bool there = change.contains(f.name);

        if (!there && f.needed)
        {
            return kind + " needs \"" + f.name + "\"";
        }

        if (there && !f.fits(change[f.name]))
        {
            return kind + ": \"" + f.name + "\" is not valid";
        }
    }

    for (const auto& [name, value] : change.object())
    {
        const auto isNamedSo = [&, n = name](const ChangeField& f)
        {
            return n == f.name;
        };

        if (name != "do" && std::ranges::none_of(fields, isNamedSo))
        {
            return kind + " has no \"" + name + "\"";
        }
    }

    return {};
}

std::string ChangeField::listProblem(const Json& list, std::size_t most, Check check)
{
    if (!list.isArray() || list.size() == 0 || list.size() > most)
    {
        return "expected a list of 1 to " + std::to_string(most) + " changes";
    }

    for (const Json& c : list.array())
    {
        if (std::string bad = check(c); !bad.empty())
        {
            return bad;
        }
    }

    return {};
}

} // namespace updraft::publish
