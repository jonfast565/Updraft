# Days and times in words

A script can run [on a schedule](fleet-console.md#on-a-schedule) that is written in English: `every weekday at 09:00 and 17:00`. The form shows what is wrong as you type,
or the next runs and a calendar. `updraftctl` takes the same words with `--when`.

The language for days is BasicBudget's, with times of day added.

## Examples

| Rule | Runs |
|---|---|
| `every weekday at 09:00 and 17:00` | Monday to Friday, twice a day |
| `every day at noon` | every day at 12:00 |
| `Mondays and Thursdays at 6:30am` | twice a week |
| `every other Friday at 22:00` | every two weeks, counted from the start date |
| `every 3 days at 04:00` | every third day, counted from the start date |
| `the 7th and 21st at 03:00` | twice a month |
| `the 31st at 23:00` | on the last day of a month that has no 31st |
| `the last day at 11pm` | on the last day of each month |
| `the first Monday at 03:00` | once a month |
| `the first and third Friday at 03:00` | twice a month |
| `the last business day at 18:00` | on the last Monday to Friday of the month |
| `the 1st every 3 months at 04:00` | four times a year, counted from the start date |
| `the 15th of March and the 30th of September at 04:00` | twice a year |
| `the 1st and a fortnight later at 03:00` | on the 1st and the 15th |
| `every weekday at 09:00 except in December` | in eleven months |
| `every Friday at 03:00 except the last Friday` | on the other Fridays |
| `the 1st, or the Friday before if it falls on a weekend, at 06:00` | moved off a weekend |
| `the 1st at 06:00, skipping weekends` | not at all when the 1st is on a weekend |
| `the 7th and 21st, but the 7th and 18th in December, at 03:00` | December has days of its own |
| `every Sunday at 03:00; the 1st at noon` | two rules, each with its time |

## What to know

- **Clock.** The days and times are those of each machine's own clock and time zone.
- **Start date.** "Every other", "every 3 days" and "every 3 months" count from the first such day on or after it (**Counts from**, `--from`). It is approved with the script, so
  machines in different time zones agree on the week. It may be up to 366 days back: sent again, a schedule keeps its rhythm.
- **Times.** `09:00`, `9:30`, `9am`, `9:30pm`, `noon` or `midnight`. A bare `9` is refused. When only one part of a rule names times, all parts use them; when several do, each has to.
- **Business days** are Monday to Friday. Holidays are not known.
- **Limits.** 300 characters, 12 runs a day, 15 minutes between two runs, 366 days until the last day. Counts go up to 366.
- **Summer time.** What falls into the hour that is left out runs when the clock has gone on. In the hour that comes twice it runs once.
- **Off at the time.** The machine runs it when it is back, within the time to catch up. Of several missed runs only the latest is made up for.
- **Old versions.** An agent or server from before this refuses such a schedule: update them first. An agent that is taken back to such a version can't read its list of schedules
  while one of these is in it, and runs none of them.

Refused, with the reason beside the field:

| Not | Because |
|---|---|
| `every weekday` | it says no time |
| `every weekday at 9` | morning or evening? Write `09:00`, `9am` or `9pm` |
| `twice a month at 03:00` | it does not say which days |
| `every second Monday of the month at 03:00` | the second Monday, or every other one? |
| `the 1st at 03:00; the 2nd at 04:00; the 3rd` | the last part has no time and two others do |
| `every day at 09:00 and 09:05` | under 15 minutes apart |

## Grammar

`,` is "then", `|` is "or", `[ ]` is optional, `{ }` is any number of times. What it does not produce is refused, with the word it stopped at. The parser
(`libs/day_rules/src/DayRuleParser.cpp`) has a function for each rule.

Upper and lower case are the same. Apostrophes are dropped, hyphens and dashes separate words, and one full stop at the end is ignored. Line breaks and control characters are refused.

```ebnf
rule          = part , { part-break , part } ;
part-break    = ";" | [ "," ] , "plus" | [ "," ] , "but" ;
part          = [ "on" ] , ( days , [ [ "," ] , cycle-tail ] | cycle , [ [ "," ] , [ "on" ] , days ] ) ,
                [ times ] , [ months-only ] , [ exception ] , [ weekend ] , [ times ] ;

times         = [ "," ] , "at" , time , { list-and , time } ;
time          = hours , ":" , minutes | hours , [ ":" , minutes ] , ( "am" | "pm" ) | "noon" | "midnight" ;

days          = day-group , { list-and , ( day-group | later ) } ;
day-group     = "the" , "end" , "of" , "the" , "month"
              | ( "every" | "each" ) , [ count ] , ( weekday-list | "weekday" | business-day )
              | weekday-list | "weekdays" | business-days
              | month , ordinals
              | [ "the" ] , ordinals , [ day-kind ] , [ [ "of" ] , months ] ;
day-kind      = weekday-list | "weekday" | business-day | "day" | "days" ;
ordinals      = ordinal , { list-and , [ "the" ] , ordinal } ;
ordinal       = ( day-number | ordinal-word ) , [ "to" , "last" ] | "last" | "next" , "to" , "last" | "penultimate" ;
day-number    = digits , [ "st" | "nd" | "rd" | "th" ] ;
ordinal-word  = unit-word | "tenth" | "eleventh" | "twelfth" | "thirteenth" | "fourteenth" | "fifteenth"
              | "sixteenth" | "seventeenth" | "eighteenth" | "nineteenth" | "twentieth" | "thirtieth"
              | ( "twenty" | "thirty" ) , unit-word ;
unit-word     = "first" | "second" | "third" | "fourth" | "fifth" | "sixth" | "seventh" | "eighth" | "ninth" ;
later         = ( "a" , ( "day" | "week" | "fortnight" ) | amount , span ) , ( "later" | "after" ) ;
span          = "day" | "days" | "week" | "weeks" | "fortnight" | "fortnights" ;

cycle         = ( "every" | "each" ) , [ count ] , period
              | "daily" | "weekly" | "biweekly" | "fortnightly" | "monthly" | "bimonthly" | "quarterly"
              | "yearly" | "annually" ;
cycle-tail    = [ "of" ] , cycle | "of" , "the" , "month" ;
count         = "other" | "second" | "third" | "fourth" | amount ;
amount        = digits | "one" | "two" | "three" | "four" | "five" | "six" | "seven" | "eight" | "nine"
              | "ten" | "eleven" | "twelve" ;
period        = "day" | "days" | "week" | "weeks" | "fortnight" | "fortnights" | "month" | "months"
              | "quarter" | "quarters" | "year" | "years" ;

months-only   = ( "in" | "during" ) , months ;
exception     = [ "," ] , ( "except" | "excluding" | "but" , "not" ) , [ "in" | "on" ] , ( months | days ) ;

weekend       = [ "," ] , ( ( "or" | "moved" , "to" | "moving" , "to" ) , target , "if" , on-weekend
                          | [ "but" ] , "if" , on-weekend , [ "," ] , [ "then" ] , target
                          | ( "skipping" | "skip" ) , "weekends" ) ;
target        = "the" , ( "friday" , "before" | "monday" , "after"
                        | weekday-word , ( "before" | "after" )
                        | ( "previous" | "next" | "nearest" | "closest" ) , weekday-word ) ;
on-weekend    = [ "it" , ( "falls" | "lands" | "is" ) | "thats" | "its" ] , [ "on" ] ,
                ( "a" , "weekend" | "the" , "weekend" | "a" , "saturday" , "or" , "sunday" ) ;
weekday-word  = "weekday" | business-day ;
business-day  = ( "business" | "working" ) , "day" ;
business-days = ( "business" | "working" ) , "days" ;

months        = month , { list-and , month } ;
weekday-list  = weekday , { list-and , weekday } ;
list-and      = "," , [ "and" ] | "and" | "&" ;
month         = "january" | "jan" | "february" | "feb" | "march" | "mar" | "april" | "apr" | "may"
              | "june" | "jun" | "july" | "jul" | "august" | "aug" | "september" | "sept" | "sep"
              | "october" | "oct" | "november" | "nov" | "december" | "dec" ;
weekday       = "monday" | "mondays" | "mon" | "tuesday" | "tuesdays" | "tue" | "tues"
              | "wednesday" | "wednesdays" | "wed" | "thursday" | "thursdays" | "thu" | "thur" | "thurs"
              | "friday" | "fridays" | "fri" | "saturday" | "saturdays" | "sat" | "sunday" | "sundays" | "sun" ;
```

The first alternative that fits is taken, and what is optional is taken whenever it fits. A number followed by a span and "later" or "after" is always a later, never a day.

- The days of a part are all its days, those of a rule all its parts'. Days that fall together count once. A part after "but" first takes the months it names from the parts before it, so it must name some.
- Days of the month are 1 to 31, and one past the end of a month is its last day. "To last" counts from the end.
- Before a weekday, the numbers at the end of the list that can count it (up to five) do; those before them are days of the month: "the 7th and the last Friday". Business days are counted up to 23.
- Weekdays with a count don't go with months. "Every N days" names no days, "every N weeks" only weekdays. Without days, a part falls on the start date's weekday or day of the month.
- "Later" adds the same days that much later. That can run into the next month.
