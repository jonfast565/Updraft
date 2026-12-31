// +--------------------------------------------------------------------------------------------------+
// | File:        DayRuleParser.h                                                                     |
// | Description: Reads a DayRule by its grammar: one function per rule (docs/schedule-rules.md).     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/day_rules/DayRule.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Reads a DayRule by its grammar: one function per rule (docs/schedule-rules.md). A function that doesn't match leaves
// the position where it found it. What each attempt expected is kept for the farthest word reached, which is where the
// message points.
class DayRuleParser
{
public:
    using Days = DayRule::Days;
    using Part = DayRule::Part;

    explicit DayRuleParser(std::string_view text);
    bool rule(std::vector<Part>* out);
    std::string message() const; // after rule() was false

private:
    struct Cycle
    {
        enum Unit
        {
            None,
            Days,
            Weeks,
            Months
        } unit = None;

        int n = 1;
    };

    struct CycleWord
    {
        std::string_view word;
        Cycle::Unit unit;
        int n;
    };

    void readWords(std::string_view text);
    bool endWord(std::string* word);
    static bool isWord(std::string_view w);
    static std::string quoted(std::string_view w);
    static bool digits(std::string_view w);

    bool stopped() const { return !m_problem.empty(); }

    bool stop(std::string why);                         // it reads, but makes no sense; false
    std::string_view word(std::size_t ahead = 0) const; // "" after the end

    bool is(std::string_view w, std::size_t ahead = 0) const { return word(ahead) == w; }

    bool take(std::string_view w);
    bool takeAny(std::initializer_list<std::string_view> ws);
    bool takeAll(std::initializer_list<std::string_view> ws);
    void want(std::string_view what);

    bool back(std::size_t to)
    {
        m_at = to;
        return false;
    }

    template <class List>
    static int indexIn(const List& names, std::string_view w);
    bool names(int (*one)(std::string_view), std::string_view wanted, std::uint16_t* out);
    static int month(std::string_view w);
    static int weekday(std::string_view w);
    bool listAnd();

    bool months(std::uint16_t* out) { return names(&month, "a month", out); }

    bool weekdayList(std::uint16_t* out) { return names(&weekday, {}, out); }

    int ordinalWord();
    int ordinal(); // 0 = none, negative counts from the end
    bool ordinals(std::vector<int>* out);

    bool businessDay(std::string_view day) { return takeAll({ "business", day }) || takeAll({ "working", day }); }

    bool weekdayWord() { return take("weekday") || businessDay("day"); }

    bool amount(int* n);
    bool count(int* n);
    int span(); // in days, 0 = none
    bool later(int* days);
    bool everyWeekday(std::vector<Days>* out);
    // The weekdays that the numbers count, and the days of the month before them; false: they make no sense.
    bool countedWeekdays(const std::vector<int>& numbers, std::uint16_t weekdays, std::vector<Days>* made);
    bool numbered(std::vector<Days>* out);
    bool dayGroup(std::vector<Days>* out);
    static void addLater(std::vector<Days>* all, std::size_t from, int offset); // to each from `from` on
    bool days(std::vector<Days>* out);
    template <class List>
    bool cycleIn(const List& all, int count, Cycle* c);
    bool period(int count, Cycle* c);
    bool cycleWord(Cycle* c);
    bool cycle(Cycle* c);
    bool cycleTail(Cycle* c);
    int time(); // minutes after midnight, -1 = none
    bool times(std::vector<int>* out);
    bool onWeekend();
    DayRule::Shift targetAfterThe();
    bool target(DayRule::Shift* shift);
    bool weekend(DayRule::Shift* s);
    bool monthsOnly(Part* p);
    bool exception(Part* p);
    bool dayAndCycle(std::vector<Days>* named, Cycle* c);
    bool apply(const Cycle& c, std::vector<Days> named, Part* p);
    bool part(Part* p);
    int partBreak(); // 1: another part, 2: one after "but", 0 = none
    bool replaceMonths(const Part& by, std::vector<Part>* earlier);
    bool shareTimes(std::vector<Part>* parts);

    std::vector<std::string> m_words;
    std::size_t m_at = 0;
    std::size_t m_far = 0;
    std::vector<std::string> m_wants;
    std::string m_problem;
};

} // namespace updraft::fleet
