// +--------------------------------------------------------------------------------------------------+
// | File:        AnsiText.h                                                                          |
// | Description: What a program printed for a terminal, read piece by piece: its colours and bold    |
// |              are kept, "\r" writes the line again, and every other sequence and control          |
// |              character is left out.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

#include <QList>
#include <QString>

namespace updraft::fleet_ui
{

// What a program printed for a terminal, read piece by piece: its colours and bold are kept, "\r" writes the line
// again, and every other sequence and control character is left out. A sequence may be cut in two by the end of a
// piece. It comes from a machine, so nothing in it can do more than colour its own text.
class UPDRAFT_FLEET_FORMS_EXPORT AnsiText
{
public:
    static constexpr int kPlain = -1;

    struct Run
    {
        QString text;
        int color = kPlain; // 0 to 7: black, red, green, yellow, blue, magenta, cyan, white
        bool bold = false;
        bool again = false; // the line so far goes first
        bool operator==(const Run&) const = default;
    };

    QList<Run> take(const QString& more);

private:
    static constexpr char16_t kEscape = 0x1B;
    static constexpr char16_t kCancel = 0x18;
    static constexpr char16_t kSubstitute = 0x1A;
    static constexpr char16_t kBell = 0x07;
    static constexpr char16_t kStringEnd = 0x9C;

    enum class In
    {
        Text,
        Escape,
        Sequence,
        String,
        StringEscape,
        OneMore
    };
    void read(QChar c, QList<Run>* out);
    void text(QChar c, QList<Run>* out);
    void put(QChar c, QList<Run>* out);
    void escape(QChar c);
    void sequence(QChar c, QList<Run>* out); // within ESC [ ...
    void string(QChar c, QList<Run>* out);   // within a title or the like, which is left out
    void style();                            // ESC [ ... m
    void set(int code);
    static bool reorders(QChar c); // marks that show text in another order than it is in

    In m_in = In::Text;
    QString m_numbers;
    int m_color = kPlain;
    bool m_bold = false;
    bool m_return = false;
};

} // namespace updraft::fleet_ui
