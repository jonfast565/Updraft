#include "DayRuleParser.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iterator>

namespace updraft::fleet
{

using Kind = DayRule::Kind;
using Shift = DayRule::Shift;
using Names = std::vector<std::string_view>;

namespace
{

constexpr std::uint16_t kWorkweek = 0b111110; // bits 1 to 5
constexpr std::string_view kWantDay = "a day, like “21st” or “the last Friday”, or “a fortnight later”";
constexpr std::string_view kWantTime = "a time, like “09:00” or “9am”";
const Names kUnits
{
    "first",
    "second",
    "third",
    "fourth",
    "fifth",
    "sixth",
    "seventh",
    "eighth",
    "ninth"
};
const Names kTeens
{
    "tenth",
    "eleventh",
    "twelfth",
    "thirteenth",
    "fourteenth",
    "fifteenth",
    "sixteenth",
    "seventeenth",
    "eighteenth",
    "nineteenth",
    "twentieth"
};
const Names kAmounts
{
    "one",
    "two",
    "three",
    "four",
    "five",
    "six",
    "seven",
    "eight",
    "nine",
    "ten",
    "eleven",
    "twelve"
};

}

// ---- words --------------------------------------------------------------------------------------------------------------

DayRuleParser::DayRuleParser(std::string_view text)
{
    if (base::Text::trimmed(text).empty())
    {
        stop("Describe the days and the time, like “every weekday at 09:00” or “the last Friday at 18:00”.");
    }
    else if (text.size() > DayRule::kMaxText)
    {
        stop("It can have at most " + std::to_string(DayRule::kMaxText) + " characters.");
    }
    else
    {
        readWords(text);
    }
}

std::string DayRuleParser::quoted(std::string_view w)
{
    return "“" + std::string(w) + "”";
}

bool DayRuleParser::digits(std::string_view w)
{
    return !w.empty() && std::all_of(w.begin(), w.end(),
                                     [](char c)
                                     {
                                         return c >= '0' && c <= '9';
                                     });
}

// Letters, digits with "st", "nd", "rd", "th", "am" or "pm" after them, or a time like 09:00 or 9:30am.
bool DayRuleParser::isWord(std::string_view w)
{
    const auto letter = [](char c)
    {
        return c >= 'a' && c <= 'z';
    };

    if (std::all_of(w.begin(), w.end(), letter))
    {
        return true;
    }

    const std::size_t end = std::size_t(std::find_if(w.begin(), w.end(), letter) - w.begin());
    const std::string_view number = w.substr(0, end), after = w.substr(end);
    const bool half = after.empty() || after == "am" || after == "pm";

    if (const std::size_t colon = number.find(':'); colon != std::string_view::npos)
    {
        return half && colon <= 2 && digits(number.substr(0, colon)) && number.size() == colon + 3 &&
               digits(number.substr(colon + 1));
    }

    return digits(number) && (half || after == "st" || after == "nd" || after == "rd" || after == "th");
}

bool DayRuleParser::endWord(std::string* w)
{
    if (w->empty())
    {
        return true;
    }

    if (!isWord(*w))
    {
        return stop("Didn't understand " + quoted(*w) +
                    ": a word is letters, a number like “21st” or a time like “09:00”.");
    }

    m_words.push_back(std::move(*w));
    w->clear();
    return true;
}

void DayRuleParser::readWords(std::string_view text)
{
    constexpr std::string_view kApostrophe = "\xE2\x80\x99";
    std::string w;

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i] >= 'A' && text[i] <= 'Z' ? char(text[i] + 32) : text[i];
        const std::string_view rest = text.substr(i);

        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == ':' && digits(w)))
        {
            w += c;
            continue;
        }

        if (c == '\'' && !w.empty())
        {
            continue;
        }

        if (rest.starts_with(kApostrophe) && !w.empty())
        {
            i += 2;
            continue;
        }

        if (!endWord(&w))
        {
            return;
        }

        if (c == ' ' || c == '-')
        {
            continue;
        }

        if (rest.size() >= 3 && rest.starts_with("\xE2\x80") && rest[2] >= '\x90' && rest[2] <= '\x95')
        {
            i += 2;
            continue;
        } // dashes

        if (c == ',' || c == ';' || c == '&')
        {
            m_words.emplace_back(1, c);
            continue;
        }

        if (c == '.' && base::Text::trimmed(rest.substr(1)).empty())
        {
            continue; // one full stop at the end
        }

        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
        {
            stop("It must be one line of plain text.");
            return;
        }

        stop("Didn't understand " +
             quoted(static_cast<unsigned char>(c) < 0x80 ? std::string(1, c)
                                                         : base::Text::leftUtf16(base::Text::sanitizeUtf8(rest), 1)) +
             ": use words, numbers like “21st”, commas and semicolons.");
        return;
    }

    endWord(&w);
}

bool DayRuleParser::stop(std::string why)
{
    if (m_problem.empty())
    {
        m_problem = std::move(why);
    }

    return false;
}

std::string_view DayRuleParser::word(std::size_t ahead) const
{
    return m_at + ahead < m_words.size() ? std::string_view(m_words[m_at + ahead]) : std::string_view();
}

bool DayRuleParser::take(std::string_view w)
{
    if (!is(w))
    {
        return false;
    }

    ++m_at;
    return true;
}

bool DayRuleParser::takeAny(std::initializer_list<std::string_view> ws)
{
    return std::any_of(ws.begin(), ws.end(),
                       [this](std::string_view w)
                       {
                           return take(w);
                       });
}

bool DayRuleParser::takeAll(std::initializer_list<std::string_view> ws)
{
    std::size_t ahead = 0;

    for (const std::string_view w : ws)
    {
        if (!is(w, ahead++))
        {
            return false;
        }
    }

    m_at += ahead;
    return true;
}

void DayRuleParser::want(std::string_view what)
{
    if (m_at > m_far)
    {
        m_wants.clear();
    }

    if (m_at < m_far)
    {
        return;
    }

    m_far = m_at;

    if (std::find(m_wants.begin(), m_wants.end(), what) == m_wants.end())
    {
        m_wants.emplace_back(what);
    }
}

// ---- lists of names ---------------------------------------------------------------------------------------------------------

template <class List>
int DayRuleParser::indexIn(const List& names, std::string_view w)
{
    const auto it = std::find(std::begin(names), std::end(names), w);
    return it == std::end(names) ? 0 : int(it - std::begin(names)) + 1;
}

// month = "january" | "jan" | ...
int DayRuleParser::month(std::string_view w)
{
    static const Names full
    {
        "january",
        "february",
        "march",
        "april",
        "may",
        "june",
        "july",
        "august",
        "september",
        "october",
        "november",
        "december"
    };

    static const Names brief
    {
        "jan",
        "feb",
        "mar",
        "apr",
        "may",
        "jun",
        "jul",
        "aug",
        "sep",
        "oct",
        "nov",
        "dec"
    };

    return w == "sept" ? 9 : std::max(indexIn(full, w), indexIn(brief, w));
}

// weekday = "monday" | "mondays" | "mon" | ...
int DayRuleParser::weekday(std::string_view w)
{
    static const Names full
    {
        "monday",
        "tuesday",
        "wednesday",
        "thursday",
        "friday",
        "saturday",
        "sunday"
    };

    static const Names brief
    {
        "mon",
        "tue",
        "wed",
        "thu",
        "fri",
        "sat",
        "sun"
    };

    if (w == "tues")
    {
        return 2;
    }

    if (w == "thur" || w == "thurs")
    {
        return 4;
    }

    const std::string_view one = w.ends_with("days") ? w.substr(0, w.size() - 1) : w;
    return std::max(indexIn(full, one), indexIn(brief, w));
}

// list-and = "," , [ "and" ] | "and" | "&"
bool DayRuleParser::listAnd()
{
    if (take(","))
    {
        take("and");
        return true;
    }

    return takeAny({ "and", "&" });
}

// months = month , { list-and , month } ; weekday-list = weekday , { list-and , weekday }
bool DayRuleParser::names(int (*one)(std::string_view), std::string_view wanted, std::uint16_t* out)
{
    if (!one(word()))
    {
        return false;
    }

    for (;;)
    {
        *out |= std::uint16_t(1u << one(word()));
        const std::size_t save = ++m_at;

        if (listAnd() && one(word()))
        {
            continue;
        }

        if (m_at != save && !wanted.empty())
        {
            want(wanted);
        }

        m_at = save;
        return true;
    }
}

// ---- numbers ---------------------------------------------------------------------------------------------------------------------

// ordinal-word = unit-word | "tenth" | ... | ( "twenty" | "thirty" ) , unit-word
int DayRuleParser::ordinalWord()
{
    if (const int unit = indexIn(kUnits, word()))
    {
        ++m_at;
        return unit;
    }

    if (const int teen = indexIn(kTeens, word()))
    {
        ++m_at;
        return 9 + teen;
    }

    if (take("thirtieth"))
    {
        return 30;
    }

    const int tens = is("twenty") ? 20 : is("thirty") ? 30 : 0, unit = indexIn(kUnits, word(1));

    if (!tens || !unit)
    {
        return 0;
    }

    m_at += 2;
    return tens + unit;
}

// ordinal = ( day-number | ordinal-word ) , [ "to" , "last" ] | "last" | "next" , "to" , "last" | "penultimate"
int DayRuleParser::ordinal()
{
    static const Names spans
    {
        "day",
        "days",
        "week",
        "weeks",
        "fortnight",
        "fortnights"
    };

    static const Names halves
    {
        "am",
        "pm"
    };

    const std::string_view w = word();

    if (digits(w) && ((indexIn(spans, word(1)) && (is("later", 2) || is("after", 2))) || indexIn(halves, word(1))))
    {
        return 0; // "60 days later", "9 am"
    }

    int n = 0;

    const std::string_view number =
        w.size() > 2 && (w.ends_with("st") || w.ends_with("nd") || w.ends_with("rd") || w.ends_with("th"))
            ? w.substr(0, w.size() - 2)
            : w;
    if (digits(number))
    {
        n = number.size() > 4 ? 9999 : std::atoi(std::string(number).c_str());

        if (n > 31)
        {
            stop("There's no day " + std::string(number.substr(0, 20)) + " in a month.");
            return 0;
        }

        if (n > 0)
        {
            ++m_at;
        }
    }
    else
    {
        n = ordinalWord();
    }

    if (n > 0)
    {
        return n > 31                      ? (stop("There's no day " + std::to_string(n) + " in a month."), 0)
               : takeAll({ "to", "last" }) ? -n
                                           : n;
    }

    if (take("last"))
    {
        return -1;
    }

    return takeAll({ "next", "to", "last" }) || take("penultimate") ? -2 : 0;
}

// ordinals = ordinal , { list-and , [ "the" ] , ordinal }
bool DayRuleParser::ordinals(std::vector<int>* out)
{
    int n = ordinal();

    if (!n)
    {
        return false;
    }

    for (;;)
    {
        out->push_back(n);
        const std::size_t save = m_at;

        if (!listAnd())
        {
            return true;
        }

        take("the");
        n = ordinal();

        if (stopped())
        {
            return false;
        }

        if (n)
        {
            continue;
        }

        want(kWantDay);
        m_at = save;
        return true;
    }
}

// amount = digits | "one" | ... | "twelve"
bool DayRuleParser::amount(int* n)
{
    const std::string_view w = word();
    const int value = !digits(w)     ? indexIn(kAmounts, w)
                      : w.size() > 9 ? DayRule::kMostCount + 1
                                     : std::atoi(std::string(w).c_str());

    if (!digits(w) && !value)
    {
        return false;
    }

    if (value < 1)
    {
        return stop("“0” never comes round; use 1 or more.");
    }

    if (value > DayRule::kMostCount)
    {
        return stop("Use a number up to " + std::to_string(DayRule::kMostCount) + ".");
    }

    *n = value;
    ++m_at;
    return true;
}

// count = "other" | "second" | "third" | "fourth" | amount
bool DayRuleParser::count(int* n)
{
    if (takeAny({ "other", "second" }))
    {
        *n = 2;
        return true;
    }

    if (take("third"))
    {
        *n = 3;
        return true;
    }

    if (take("fourth"))
    {
        *n = 4;
        return true;
    }

    return amount(n);
}

// span = "day" | "days" | "week" | "weeks" | "fortnight" | "fortnights"
int DayRuleParser::span()
{
    return takeAny({ "day", "days" })               ? 1
           : takeAny({ "week", "weeks" })           ? 7
           : takeAny({ "fortnight", "fortnights" }) ? 14
                                                    : 0;
}

// later = ( "a" , ( "day" | "week" | "fortnight" ) | amount , span ) , ( "later" | "after" )
bool DayRuleParser::later(int* days)
{
    const std::size_t start = m_at;
    int n = 1, unit = 0;

    if (take("a"))
    {
        unit = take("day") ? 1 : take("week") ? 7 : take("fortnight") ? 14 : 0;
    }
    else if (amount(&n))
    {
        unit = span();
    }
    else
    {
        return false;
    }

    if (unit && takeAny({ "later", "after" }))
    {
        if (n * unit > DayRule::kMostCount)
        {
            return stop("“Later” can be at most " + std::to_string(DayRule::kMostCount) + " days.");
        }

        *days = n * unit;
        return true;
    }

    want(unit ? "“later”" : "“days”, “weeks” or “fortnight”");
    return back(start);
}

// ---- days ------------------------------------------------------------------------------------------------------------------------

// ( "every" | "each" ) , [ count ] , ( weekday-list | "weekday" | business-day )
bool DayRuleParser::everyWeekday(std::vector<Days>* out)
{
    const std::size_t start = m_at;
    Days d;
    d.kind = Kind::Weekly;

    if (!takeAny({ "every", "each" }) || (!count(&d.step) && stopped()))
    {
        return back(start);
    }

    if (!weekdayList(&d.weekdays))
    {
        if (!weekdayWord())
        {
            return back(start);
        }

        d.weekdays = kWorkweek;
    }

    out->push_back(std::move(d));
    return true;
}

// [ "the" ] , ordinals , [ day-kind ] , [ [ "of" ] , months ]
bool DayRuleParser::numbered(std::vector<Days>* out)
{
    const std::size_t start = m_at;
    std::vector<int> list;
    std::vector<Days> made(1);
    std::uint16_t weekdays = 0;
    take("the");

    if (!ordinals(&list))
    {
        return back(start);
    }

    if (weekdayList(&weekdays))
    {
        // The numbers at the end that can count a weekday do, and any before them are days of the month.
        auto split = list.end();

        while (split != list.begin() && std::abs(*(split - 1)) <= 5)
        {
            --split;
        }

        if (split == list.end())
        {
            return stop("A month has at most five of each weekday: the " + std::to_string(std::abs(list.back())) +
                        (list.back() > 0 ? "th" : "th-to-last") + " one doesn't come round.");
        }

        made[0].nths.assign(list.begin(), split);

        if (split == list.begin())
        {
            made.clear();
        }

        Days d;
        d.kind = Kind::NthWeekday;
        d.nths.assign(split, list.end());
        d.weekdays = weekdays;
        made.push_back(std::move(d));
    }
    else if (weekdayWord())
    {
        if (std::any_of(list.begin(), list.end(),
                        [](int n)
                        {
                            return std::abs(n) > 23;
                        }))
        {
            return stop("A month has at most 23 business days.");
        }

        made[0].kind = Kind::BusinessDays;
        made[0].nths = std::move(list);
    }
    else
    {
        takeAny({ "day", "days" });
        made[0].nths = std::move(list);
    }

    const std::size_t save = m_at;
    std::uint16_t in = 0;
    take("of");

    if (!months(&in))
    {
        m_at = save;
    }

    for (Days& d : made)
    {
        d.months = in;
        out->push_back(std::move(d));
    }

    return true;
}

// day-group = "the" , "end" , "of" , "the" , "month" | every-weekday | weekday-list | "weekdays" | business-days | month , ordinals | numbered
bool DayRuleParser::dayGroup(std::vector<Days>* out)
{
    const std::size_t start = m_at;
    Days d;

    if (takeAll({ "the", "end", "of", "the", "month" }))
    {
        d.nths = { -1 };
        out->push_back(std::move(d));
        return true;
    }

    if (is("every") || is("each"))
    {
        return everyWeekday(out);
    }

    if (weekdayList(&d.weekdays) || take("weekdays") || businessDay("days"))
    {
        d.kind = Kind::Weekly;

        if (!d.weekdays)
        {
            d.weekdays = kWorkweek;
        }

        out->push_back(std::move(d));
        return true;
    }

    if (const int m = month(word()))
    {
        ++m_at;
        d.months = std::uint16_t(1u << m);

        if (!ordinals(&d.nths))
        {
            return back(start);
        }

        out->push_back(std::move(d));
        return true;
    }

    return numbered(out);
}

// days = day-group , { list-and , ( day-group | later ) }
bool DayRuleParser::days(std::vector<Days>* out)
{
    std::vector<Days> got;

    if (!dayGroup(&got))
    {
        return false;
    }

    std::size_t group = 0; // where the last day-group's days start, for a "later" after it
    for (;;)
    {
        const std::size_t save = m_at, before = got.size();
        int offset = 0;

        if (!listAnd())
        {
            break;
        }

        if (dayGroup(&got))
        {
            group = before;
            continue;
        }

        if (stopped())
        {
            return false;
        }

        if (later(&offset))
        {
            for (std::size_t i = group; i < got.size(); ++i)
            {
                got[i].later.push_back(offset);
            }

            continue;
        }

        if (stopped())
        {
            return false;
        }

        want(kWantDay);
        m_at = save;
        break;
    }

    out->insert(out->end(), got.begin(), got.end());
    return true;
}

// cycle = ( "every" | "each" ) , [ count ] , period | "daily" | "weekly" | ...
bool DayRuleParser::cycle(Cycle* c)
{
    struct Name
    {
        std::string_view word;
        Cycle::Unit unit;
        int n;
    };

    static constexpr Name periods[] =
    {
        {
            "day",
            Cycle::Days,
            1
        },
        {
            "days",
            Cycle::Days,
            1
        },
        {
            "week",
            Cycle::Weeks,
            1
        },
        {
            "weeks",
            Cycle::Weeks,
            1
        },
        {
            "fortnight",
            Cycle::Weeks,
            2
        },
        {
            "fortnights",
            Cycle::Weeks,
            2
        },
        {
            "month",
            Cycle::Months,
            1
        },
        {
            "months",
            Cycle::Months,
            1
        },
        {
            "quarter",
            Cycle::Months,
            3
        },
        {
            "quarters",
            Cycle::Months,
            3
        },
        {
            "year",
            Cycle::Months,
            12
        },
        {
            "years",
            Cycle::Months,
            12
        }
    };

    static constexpr Name single[] =
    {
        {
            "daily",
            Cycle::Days,
            1
        },
        {
            "weekly",
            Cycle::Weeks,
            1
        },
        {
            "biweekly",
            Cycle::Weeks,
            2
        },
        {
            "fortnightly",
            Cycle::Weeks,
            2
        },
        {
            "monthly",
            Cycle::Months,
            1
        },
        {
            "bimonthly",
            Cycle::Months,
            2
        },
        {
            "quarterly",
            Cycle::Months,
            3
        },
        {
            "yearly",
            Cycle::Months,
            12
        },
        {
            "annually",
            Cycle::Months,
            12
        }
    };

    const std::size_t start = m_at;
    const auto one = [&](const auto& names, int n)
    {
        const auto it = std::find_if(std::begin(names), std::end(names),
                                     [this](const Name& x)
                                     {
                                         return is(x.word);
                                     });

        if (it == std::end(names))
        {
            return false;
        }

        ++m_at;
        c->unit = it->unit;
        c->n = it->n * n;
        return true;
    };

    if (!takeAny({ "every", "each" }))
    {
        return one(single, 1);
    }

    int n = 1;

    if (!count(&n) && stopped())
    {
        return false;
    }

    if (one(periods, n))
    {
        return true;
    }

    want("how often, like “week”, “3 months” or “Friday”");
    return back(start);
}

// cycle-tail = [ "of" ] , cycle | "of" , "the" , "month"
bool DayRuleParser::cycleTail(Cycle* c)
{
    const std::size_t start = m_at;
    take("of");

    if (cycle(c))
    {
        return true;
    }

    if (stopped())
    {
        return false;
    }

    m_at = start;

    if (!takeAll({ "of", "the", "month" }))
    {
        return false;
    }

    *c = { Cycle::Months, 1 };
    return true;
}

// ---- times -----------------------------------------------------------------------------------------------------------------------

// time = hh:mm | h[:mm] , ( "am" | "pm" ) | "noon" | "midnight"
int DayRuleParser::time()
{
    if (take("noon"))
    {
        return 12 * 60;
    }

    if (take("midnight"))
    {
        return 0;
    }

    const std::size_t start = m_at;
    std::string_view w = word();

    if (w.empty() || w[0] < '0' || w[0] > '9')
    {
        return -1;
    }

    ++m_at;
    int half = w.ends_with("am") ? 1 : w.ends_with("pm") ? 2 : 0;

    if (half)
    {
        w.remove_suffix(2);
    }
    else
    {
        half = take("am") ? 1 : take("pm") ? 2 : 0;
    }

    const std::size_t colon = w.find(':');
    const std::string_view hour = w.substr(0, colon);
    const bool written = digits(hour) && hour.size() <= 2 && (half || colon != std::string_view::npos);
    const int h = written ? std::atoi(std::string(hour).c_str()) : -1,
              m = colon == std::string_view::npos ? 0 : std::atoi(std::string(w.substr(colon + 1)).c_str());

    if (h < (half ? 1 : 0) || h > (half ? 12 : 23) || m > 59)
    {
        m_at = start;
        return -1;
    }

    return (half ? h % 12 + (half == 2 ? 12 : 0) : h) * 60 + m;
}

// times = [ "," ] , "at" , time , { list-and , time }
bool DayRuleParser::times(std::vector<int>* out)
{
    const std::size_t start = m_at;
    take(",");

    if (!take("at"))
    {
        return back(start);
    }

    int t = time();

    if (t < 0)
    {
        want(kWantTime);
        return back(start);
    }

    for (;;)
    {
        out->push_back(t);
        const std::size_t save = m_at;

        if (!listAnd())
        {
            break;
        }

        t = time();

        if (t >= 0)
        {
            continue;
        }

        want("another time, or “;” before other days");
        m_at = save;
        break;
    }

    std::sort(out->begin(), out->end());
    out->erase(std::unique(out->begin(), out->end()), out->end());
    return true;
}

// ---- weekends --------------------------------------------------------------------------------------------------------------------

// on-weekend = [ "it" , ( "falls" | "lands" | "is" ) | "thats" | "its" ] , [ "on" ] , ( "a" , "weekend" | "the" , "weekend" | "a" , "saturday" , "or" , "sunday" )
bool DayRuleParser::onWeekend()
{
    const std::size_t start = m_at;

    if (take("it"))
    {
        if (!takeAny({ "falls", "lands", "is" }))
        {
            return back(start);
        }
    }
    else
    {
        takeAny({ "thats", "its" });
    }

    take("on");

    if (takeAll({ "a", "weekend" }) || takeAll({ "the", "weekend" }) || takeAll({ "a", "saturday", "or", "sunday" }))
    {
        return true;
    }

    want("“a weekend” or “a Saturday or Sunday”");
    return back(start);
}

// target = "the" , ( "friday" , "before" | "monday" , "after" | weekday-word , ( "before" | "after" ) | ( "previous" | "next" | "nearest" | "closest" ) , weekday-word )
bool DayRuleParser::target(Shift* s)
{
    const std::size_t start = m_at;
    const auto to = [s](Shift shift)
    {
        *s = shift;
        return true;
    };

    if (take("the"))
    {
        if (takeAll({ "friday", "before" }))
        {
            return to(Shift::Before);
        }

        if (takeAll({ "monday", "after" }))
        {
            return to(Shift::After);
        }

        if (weekdayWord())
        {
            if (take("before"))
            {
                return to(Shift::Before);
            }

            if (take("after"))
            {
                return to(Shift::After);
            }
        }
        else
        {
            const Shift shift = take("previous")                    ? Shift::Before
                                : take("next")                      ? Shift::After
                                : takeAny({ "nearest", "closest" }) ? Shift::Nearest
                                                                    : Shift::None;
            if (shift != Shift::None && weekdayWord())
            {
                return to(shift);
            }
        }
    }

    m_at = start;
    want("where a weekend date goes, like “the Friday before” or “the next business day”");
    return false;
}

// weekend = [ "," ] , ( ( "or" | "moved" , "to" | "moving" , "to" ) , target , "if" , on-weekend
//                     | [ "but" ] , "if" , on-weekend , [ "," ] , [ "then" ] , target | ( "skipping" | "skip" ) , "weekends" )
bool DayRuleParser::weekend(Shift* s)
{
    const std::size_t start = m_at;
    Shift to = Shift::None;
    const auto done = [&]
    {
        *s = to;
        return true;
    };

    take(",");

    if (take("or") || takeAll({ "moved", "to" }) || takeAll({ "moving", "to" }))
    {
        if (!target(&to))
        {
            return back(start);
        }

        if (!take("if"))
        {
            want("“if it falls on a weekend”");
        }
        else if (onWeekend())
        {
            return done();
        }

        return back(start);
    }

    const std::size_t but = m_at;
    take("but");

    if (take("if"))
    {
        if (!onWeekend())
        {
            return back(start);
        }

        take(",");
        take("then");
        return target(&to) ? done() : back(start);
    }

    m_at = but;

    if (takeAny({ "skipping", "skip" }))
    {
        to = Shift::Skip;

        if (take("weekends"))
        {
            return done();
        }

        want("“weekends”");
    }

    return back(start);
}

// ---- parts -----------------------------------------------------------------------------------------------------------------------

// months-only = ( "in" | "during" ) , months
bool DayRuleParser::monthsOnly(Part* p)
{
    const std::size_t start = m_at;

    if (!takeAny({ "in", "during" }))
    {
        return false;
    }

    if (months(&p->inMonths))
    {
        return true;
    }

    want("a month");
    return back(start);
}

// exception = [ "," ] , ( "except" | "excluding" | "but" , "not" ) , [ "in" | "on" ] , ( months | days )
bool DayRuleParser::exception(Part* p)
{
    const std::size_t start = m_at;
    take(",");

    if (!takeAny({ "except", "excluding" }) && !takeAll({ "but", "not" }))
    {
        return back(start);
    }

    takeAny({ "in", "on" });

    if (months(&p->exceptMonths) || days(&p->without))
    {
        return true;
    }

    if (stopped())
    {
        return false;
    }

    want("what's left out, like “December” or “the last Friday”");
    return back(start);
}

// days , [ [ "," ] , cycle-tail ] | cycle , [ [ "," ] , [ "on" ] , days ]
bool DayRuleParser::dayAndCycle(std::vector<Days>* named, Cycle* c)
{
    const bool first = days(named);

    if (stopped() || (!first && !cycle(c)))
    {
        return false;
    }

    const std::size_t save = m_at;
    take(",");

    if (!first)
    {
        take("on");
    }

    if (!(first ? cycleTail(c) : days(named)))
    {
        m_at = save;
    }

    return !stopped();
}

// What the cycle means for the days.
bool DayRuleParser::apply(const Cycle& c, std::vector<Days> named, Part* p)
{
    const auto any = [&named](auto what)
    {
        return std::any_of(named.begin(), named.end(), what);
    };

    Days d;

    if (c.unit == Cycle::Days)
    {
        if (!named.empty())
        {
            return stop("“Every so many days” can't also name days: say “every 3 days”, or name the days alone.");
        }

        d.kind = Kind::Daily;
        d.step = c.n;
    }
    else if (c.unit == Cycle::Weeks)
    {
        if (any(
                [](const Days& x)
                {
                    return x.kind != Kind::Weekly;
                }))
        {
            return stop("“Every so many weeks” goes with weekdays, like “every 2 weeks on Friday”.");
        }

        d.kind = Kind::Weekly;
        p->everyWeeks = c.n;
    }
    else if (c.unit == Cycle::Months)
    {
        if (any(
                [](const Days& x)
                {
                    return x.kind == Kind::Weekly && x.step > 1;
                }))
        {
            return stop(
                "That could mean two things: say “the second Monday” for one a month, or “every other Monday” for every two weeks.");
        }

        d.nths = { 0 }; // the start date's day
        p->everyMonths = c.n;
    }

    if (named.empty())
    {
        named.push_back(std::move(d));
    }

    p->days = std::move(named);
    return true;
}

// part = [ "on" ] , day-and-cycle , [ times ] , [ months-only ] , [ exception ] , [ weekend ] , [ times ]
bool DayRuleParser::part(Part* p)
{
    std::vector<Days> named;
    Cycle c;
    const std::size_t start = m_at;
    take("on");

    if (!dayAndCycle(&named, &c))
    {
        if (!stopped())
        {
            want("days, like “the 7th and 21st”, or how often, like “every other Friday”");
        }

        return back(start);
    }

    times(&p->times);
    monthsOnly(p);
    exception(p);

    if (!stopped())
    {
        weekend(&p->shift);
    }

    if (p->times.empty())
    {
        times(&p->times);
    }

    return !stopped() && apply(c, std::move(named), p);
}

// part-break = ";" | [ "," ] , "plus" | [ "," ] , "but"
int DayRuleParser::partBreak()
{
    const std::size_t start = m_at;

    if (take(";"))
    {
        return 1;
    }

    take(",");

    if (take("plus"))
    {
        return 1;
    }

    if (take("but"))
    {
        return 2;
    }

    m_at = start;
    want("“;”, “plus” or “but” before another part, or the end");
    return 0;
}

// A part after "but" takes the months it names away from the parts before it.
bool DayRuleParser::replaceMonths(const Part& by, std::vector<Part>* earlier)
{
    std::uint16_t in = by.inMonths;

    for (const Days& d : by.days)
    {
        in |= d.months;
    }

    if (!in)
    {
        return stop("Say which months “but” changes, like “the 7th and 21st, but the 7th and 18th in December”.");
    }

    for (Part& p : *earlier)
    {
        p.exceptMonths |= in;
    }

    return true;
}

// Times that only one part names are everybody's.
bool DayRuleParser::shareTimes(std::vector<Part>* parts)
{
    const auto timed = [](const Part& p)
    {
        return !p.times.empty();
    };

    const auto with = std::count_if(parts->begin(), parts->end(), timed);

    if (with == 0)
    {
        return stop("Say at what time, like “at 03:00”.");
    }

    if (with == std::ptrdiff_t(parts->size()))
    {
        return true;
    }

    if (with > 1)
    {
        return stop("Some of its parts have a time and others don't: give each one its own, or only one of them.");
    }

    const std::vector<int> shared = std::find_if(parts->begin(), parts->end(), timed)->times;
    for (Part& p : *parts)
    {
        p.times = shared;
    }

    return true;
}

// rule = part , { part-break , part }
bool DayRuleParser::rule(std::vector<Part>* out)
{
    if (stopped())
    {
        return false;
    }

    for (int joined = 1;;)
    {
        Part p;

        if (!part(&p) || (joined == 2 && !replaceMonths(p, out)))
        {
            return false;
        }

        out->push_back(std::move(p));

        if (m_at >= m_words.size())
        {
            return shareTimes(out);
        }

        joined = partBreak();

        if (!joined)
        {
            return false;
        }
    }
}

// The word it stopped at, what came before, and what would fit.
std::string DayRuleParser::message() const
{
    if (stopped())
    {
        return m_problem;
    }

    const std::string w = m_far < m_words.size() ? m_words[m_far] : std::string();

    if (w == "twice" || w == "once" || w == "times")
    {
        return "Say which days rather than how many: “the 1st and 15th”, “the first and third Friday”…";
    }

    if (m_far == 0 && (w == "in" || w == "during" || w == "except"))
    {
        return "Say which days first, like “the 7th and 21st in December”.";
    }

    std::string before, expected;

    for (std::size_t i = m_far > 8 ? m_far - 8 : 0; i < m_far; ++i)
    {
        before += (m_words[i] == "," || m_words[i] == ";" || before.empty() ? "" : " ") + m_words[i];
    }

    for (std::size_t i = 0; i < m_wants.size(); ++i)
    {
        expected += (i == 0 ? "" : i + 1 == m_wants.size() ? " or " : ", ") + m_wants[i];
    }

    if (w.empty())
    {
        return quoted(before) + " stops short: expected " + expected + ".";
    }

    return "Didn't understand " + quoted(w) + (before.empty() ? "" : " after " + quoted(before)) + ": expected " +
           expected + ".";
}

} // namespace updraft::fleet
