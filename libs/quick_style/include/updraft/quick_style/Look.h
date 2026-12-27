// +--------------------------------------------------------------------------------------------------+
// | File:        Look.h                                                                              |
// | Description: The main colour and the gray of light and dark mode while they are being chosen.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Palette.h"
#include "updraft/quick_style/Theme.h"

#include <QStringList>

namespace updraft::quick_style
{

// The main colour and the gray of light and dark mode while they are being chosen. Nothing changes until save().
class UPDRAFT_QUICK_STYLE_EXPORT Look : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QStringList texts READ texts NOTIFY changed FINAL) // by Theme::Slot, as typed: "#2356d8"
    Q_PROPERTY(QStringList problems READ problems NOTIFY changed FINAL)
    Q_PROPERTY(QStringList hints READ hints NOTIFY changed FINAL) // what is used instead of one that can't be read
    Q_PROPERTY(updraft::quick_style::Palette light READ light NOTIFY changed FINAL)
    Q_PROPERTY(updraft::quick_style::Palette dark READ dark NOTIFY changed FINAL)
    Q_PROPERTY(bool ready READ ready NOTIFY changed FINAL)
    Q_PROPERTY(bool standard READ standard NOTIFY changed FINAL)
public:
    explicit Look(QObject* parent = nullptr);

    QStringList texts() const { return m_texts; }

    QStringList problems() const;
    QStringList hints() const;

    Palette light() const { return palette(false); }

    Palette dark() const { return palette(true); }

    bool ready() const;

    bool standard() const { return m_texts == standards(); }

    static QStringList standards();
    static QColor read(const QString& text); // six hex digits, with or without #; otherwise invalid

    Q_INVOKABLE void begin(); // from what is in use
    Q_INVOKABLE void set(int slot, const QString& text);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void pick(int slot); // the system's colour window
    Q_INVOKABLE void save() const;
    Q_INVOKABLE QStringList choices(int slot) const; // some to start from, the standard one first
    Q_INVOKABLE QString nameOf(int slot, int choice) const;

signals:
    void changed();

private:
    Palette palette(bool dark) const;
    QStringList m_texts;
};

} // namespace updraft::quick_style
