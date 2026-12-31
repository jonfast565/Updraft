// +--------------------------------------------------------------------------------------------------+
// | File:        Theme.h                                                                             |
// | Description: The colours, sizes and speeds every Qt Quick window is drawn with.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Palette.h"

#include <QColor>
#include <QFont>
#include <QList>
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

class QJSEngine;
class QSettings;
class QQmlEngine;

namespace updraft::quick_style
{

// The colours, sizes and speeds every Qt Quick window is drawn with. Follows the system between light and dark.
class UPDRAFT_QUICK_STYLE_EXPORT Theme : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool dark READ dark NOTIFY changed FINAL)
    Q_PROPERTY(QColor ground READ ground NOTIFY changed FINAL) // the sidebar
    Q_PROPERTY(QColor panel READ panel NOTIFY changed FINAL)   // the list
    Q_PROPERTY(QColor page READ page NOTIFY changed FINAL)     // the detail
    Q_PROPERTY(QColor raised READ raised NOTIFY changed FINAL) // menus and sheets
    Q_PROPERTY(QColor line READ line NOTIFY changed FINAL)
    Q_PROPERTY(QColor edge READ edge NOTIFY changed FINAL) // the outline of a control
    Q_PROPERTY(QColor hover READ hover NOTIFY changed FINAL)
    Q_PROPERTY(QColor selected READ selected NOTIFY changed FINAL)
    Q_PROPERTY(QColor ink READ ink NOTIFY changed FINAL)
    Q_PROPERTY(QColor muted READ muted NOTIFY changed FINAL)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed FINAL)
    Q_PROPERTY(QColor onAccent READ onAccent NOTIFY changed FINAL)
    Q_PROPERTY(QList<QColor> tones READ tones NOTIFY changed FINAL) // text colours, by ui_style::Tone
    Q_PROPERTY(QList<QColor> terminal READ terminal NOTIFY changed
                   FINAL) // what a program printed: black, red, green, yellow, blue, magenta, cyan, white
    Q_PROPERTY(QList<QColor> tints READ tints NOTIFY changed FINAL) // backgrounds for them
    Q_PROPERTY(QList<QColor> hues READ hues NOTIFY changed FINAL)   // tiles
    Q_PROPERTY(QString mono READ mono CONSTANT FINAL)
    Q_PROPERTY(QString version READ version CONSTANT FINAL) // of Updraft, for the corner of a window
    // The sizes of text, and there are no others. Titles are bold, whatever else stands out is semi-bold.
    Q_PROPERTY(int fine READ fine CONSTANT FINAL) // fine print under a sidebar: version, server, time
    Q_PROPERTY(
        int small READ small CONSTANT FINAL)      // what goes with a text: second lines, hints, badges; never a heading
    Q_PROPERTY(int body READ body CONSTANT FINAL) // text, controls, names in lists, headings of groups and columns
    Q_PROPERTY(int title READ title CONSTANT FINAL)       // the name of a page or a sheet
    Q_PROPERTY(int display READ display CONSTANT FINAL)   // the figures of the overview
    Q_PROPERTY(int control READ control CONSTANT FINAL)   // the height of a button or a field
    Q_PROPERTY(int row READ row CONSTANT FINAL)           // of a row with a second line
    Q_PROPERTY(int slim READ slim CONSTANT FINAL)         // of a row with one
    Q_PROPERTY(int header READ header CONSTANT FINAL)     // of the name over a list or a page
    Q_PROPERTY(int pad READ pad CONSTANT FINAL)           // from the edge of a pane to what is in it
    Q_PROPERTY(int quick READ quick NOTIFY changed FINAL) // milliseconds; 0 when less movement is asked for
    Q_PROPERTY(int calm READ calm NOTIFY changed FINAL)
public:
    static Theme* instance();
    static Theme* create(QQmlEngine*, QJSEngine*);
    // One engine's windows get a main colour of their own (a publisher's); light, dark and the gray stay the shared
    // ones.
    static void brand(QQmlEngine* engine, const QColor& main);
    static constexpr int kHues = 6;
    static int hueOf(const QString& name); // the same tile colour for a name everywhere
    void force(std::optional<bool> dark);  // for pictures: not what the system says

    // The main colour and the gray a person chose for each mode; an invalid one is the standard.
    enum Slot
    {
        LightMain,
        LightGray,
        DarkMain,
        DarkGray,
        Slots
    };
    Q_ENUM(Slot)
    void keepIn(std::unique_ptr<QSettings> settings); // the agent and the console share one, so they look alike
    static std::unique_ptr<QSettings> sharedSettings();
    void choose(const QList<QColor>& colours); // by Slot

    QColor chosen(int slot) const { return m_chosen.value(slot); }

    bool dark() const { return m_dark; }

    QColor ground() const { return now().ground; }

    QColor panel() const { return now().page; }

    QColor page() const { return now().page; }

    QColor raised() const { return now().raised; }

    QColor line() const { return now().line; }

    QColor edge() const { return now().edge; }

    QColor hover() const;

    QColor selected() const { return now().selected; }

    QColor ink() const { return now().ink; }

    QColor muted() const { return now().muted; }

    QColor accent() const { return now().accent; }

    QColor onAccent() const { return now().onAccent; }

    QList<QColor> tones() const;
    QList<QColor> terminal() const;
    QList<QColor> tints() const;
    QList<QColor> hues() const;
    static QString mono();
    static QString version();

    static int fine() { return 10; }

    static int small() { return 11; }

    static int body() { return 13; }

    static int title() { return 16; }

    static int display() { return 20; }

    static int control() { return 28; }

    static int row() { return 40; }

    static int slim() { return 28; }

    static int header() { return 40; }

    static int pad() { return 14; }

    int quick() const { return m_still ? 0 : 120; }

    int calm() const { return m_still ? 0 : 200; }

signals:
    void changed();

private:
    explicit Theme(QObject* parent = nullptr);
    Theme(const Theme* shared, const QColor& main, QObject* parent);
    void mirror(const Theme& shared, const QColor& main);
    ~Theme() override;
    void load();
    void use(const QList<QColor>& colours);

    const Palette& now() const { return m_dark ? m_night : m_day; }

    void follow();

    QColor pick(QRgb light, QRgb dark) const { return QColor(m_dark ? dark : light); }

    std::optional<bool> m_forced;
    std::unique_ptr<QSettings> m_settings;
    QList<QColor> m_chosen = QList<QColor>(Slots, QColor()); // not in braces: that is a list of two
    Palette m_day{ false };
    Palette m_night{ true };
    bool m_dark = false;
    bool m_still = false;
};

} // namespace updraft::quick_style
