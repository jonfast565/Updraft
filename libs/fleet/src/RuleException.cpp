#include "updraft/fleet/RuleException.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/rule_lang/RuleParser.h"

namespace updraft::fleet
{

using base::Json;

bool RuleException::refuse(std::string* why, const std::string& reason)
{
    if (why)
    {
        *why = reason;
    }

    return false;
}

std::string RuleException::day(base::TimePoint t)
{
    return base::Time::toIso(t).substr(0, 10);
}

std::optional<base::TimePoint> RuleException::dayStart(std::string_view text)
{
    if (text.size() != 10)
    {
        return std::nullopt;
    }

    const auto iso = base::Time::parseIso(std::string(text) + "T00:00:00Z");

    return iso && day(*iso) == text ? iso : std::nullopt; // no 30 February
}

bool RuleException::validReason(std::string_view text)
{
    return !base::Text::trimmed(std::string(text)).empty() && AuditEntry::isPlain(text) &&
           base::Text::utf16Length(text) <= kMaxReasonChars;
}

bool RuleException::read(const Json& body, base::TimePoint now, RuleException* out, std::string* why)
{
    if (!body.isObject() || body.object().size() != 2 || !body["reason"].isString() || !body["until"].isString())
    {
        return refuse(why, "expected {\"reason\": \"...\", \"until\": \"YYYY-MM-DD\"}");
    }

    const std::string& reason = body["reason"].asString();
    const std::string& until = body["until"].asString();

    if (!validReason(reason))
    {
        return refuse(why, "an exception needs a reason of at most " + std::to_string(kMaxReasonChars) +
                               " characters, on one line");
    }

    if (!dayStart(until))
    {
        return refuse(why, "until must be a day like 2027-03-01");
    }

    if (until < day(now))
    {
        return refuse(why, "until is in the past");
    }

    if (until > day(now + std::chrono::hours(24 * kMaxDays)))
    {
        return refuse(why, "an exception lasts a year at most");
    }

    out->reason = base::Text::trimmed(reason);
    out->until = until;
    return true;
}

void RuleException::apply(Finding* f) const
{
    if (f->verdict == Verdict::Fail)
    {
        f->verdict = Verdict::Excepted;
    }
}

bool RuleException::sameTest(const ComplianceRule& a, const ComplianceRule& b)
{
    const auto test = [](ComplianceRule r)
    {
        r.title = "x";
        r.fix.reset();
        return RuleParser::toJson(r).dump();
    };

    return test(a) == test(b);
}

} // namespace updraft::fleet
