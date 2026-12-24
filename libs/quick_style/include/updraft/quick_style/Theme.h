#pragma once
#include "updraft/quick_style/Export.h"

#include <QColor>
#include <QFont>
#include <QList>
#include <QObject>
#include <QtQml/qqmlregistration.h>

#include <optional>

class QJSEngine;
class QQmlEngine;

namespace updraft::quick_style {

// The colours, sizes and speeds every Qt Quick window is drawn with. Follows the system between light and dark.
class UPDRAFT_QUICK_STYLE_EXPORT Theme : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool dark READ dark NOTIFY changed FINAL)
    Q_PROPERTY(QColor ground READ ground NOTIFY changed FINAL)    // the sidebar
    Q_PROPERTY(QColor panel READ panel NOTIFY changed FINAL)      // the list
    Q_PROPERTY(QColor page READ page NOTIFY changed FINAL)        // the detail
    Q_PROPERTY(QColor sky READ sky NOTIFY changed FINAL)          // the band at the top of a detail
    Q_PROPERTY(QColor raised READ raised NOTIFY changed FINAL)    // menus and sheets
    Q_PROPERTY(QColor line READ line NOTIFY changed FINAL)
    Q_PROPERTY(QColor edge READ edge NOTIFY changed FINAL)        // the outline of a control
    Q_PROPERTY(QColor hover READ hover NOTIFY changed FINAL)
    Q_PROPERTY(QColor selected READ selected NOTIFY changed FINAL)
    Q_PROPERTY(QColor ink READ ink NOTIFY changed FINAL)
    Q_PROPERTY(QColor muted READ muted NOTIFY changed FINAL)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed FINAL)
    Q_PROPERTY(QColor onAccent READ onAccent NOTIFY changed FINAL)
    Q_PROPERTY(QList<QColor> tones READ tones NOTIFY changed FINAL)   // text colours, by ui_style::Tone
    Q_PROPERTY(QList<QColor> tints READ tints NOTIFY changed FINAL)   // backgrounds for them
    Q_PROPERTY(QList<QColor> hues READ hues NOTIFY changed FINAL)     // tiles
    Q_PROPERTY(QString mono READ mono CONSTANT FINAL)
    Q_PROPERTY(int small READ small CONSTANT FINAL)
    Q_PROPERTY(int body READ body CONSTANT FINAL)
    Q_PROPERTY(int lead READ lead CONSTANT FINAL)
    Q_PROPERTY(int title READ title CONSTANT FINAL)
    Q_PROPERTY(int display READ display CONSTANT FINAL)
    Q_PROPERTY(int control READ control CONSTANT FINAL)          // the height of a button or a field
    Q_PROPERTY(int row READ row CONSTANT FINAL)                  // of a row with a second line
    Q_PROPERTY(int slim READ slim CONSTANT FINAL)              // of a row with one
    Q_PROPERTY(int header READ header CONSTANT FINAL)            // of the name over a list or a page
    Q_PROPERTY(int pad READ pad CONSTANT FINAL)                  // from the edge of a pane to what is in it
    Q_PROPERTY(int quick READ quick NOTIFY changed FINAL)        // milliseconds; 0 when less movement is asked for
    Q_PROPERTY(int calm READ calm NOTIFY changed FINAL)
public:
    static Theme *instance();
    static Theme *create(QQmlEngine *, QJSEngine *);
    static constexpr int kHues = 6;
    static int hueOf(const QString &name);         // the same tile colour for a name everywhere
    void force(std::optional<bool> dark);          // for pictures: not what the system says

    bool dark() const { return m_dark; }
    QColor ground() const { return pick(0xe3ebf5, 0x111a2b); }
    QColor panel() const { return pick(0xf3f7fb, 0x172135); }
    QColor page() const { return pick(0xffffff, 0x1c2840); }
    QColor sky() const { return pick(0xe9f1fd, 0x22314f); }
    QColor raised() const { return pick(0xffffff, 0x283654); }
    QColor line() const { return pick(0xd3ddea, 0x2e3c59); }
    QColor edge() const { return pick(0x76839a, 0x7384a3); }
    QColor hover() const;
    QColor selected() const { return pick(0xcfe0fb, 0x294070); }
    QColor ink() const { return pick(0x14233b, 0xe9effa); }
    QColor muted() const { return pick(0x4c5c74, 0xa3b2cb); }
    QColor accent() const { return pick(0x2356d8, 0x8db4ff); }
    QColor onAccent() const { return pick(0xffffff, 0x0f1c36); }
    QList<QColor> tones() const;
    QList<QColor> tints() const;
    QList<QColor> hues() const;
    static QString mono();
    static int small() { return 12; }
    static int body() { return 13; }
    static int lead() { return 14; }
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
    explicit Theme(QObject *parent = nullptr);
    void follow();
    QColor pick(QRgb light, QRgb dark) const { return QColor(m_dark ? dark : light); }
    std::optional<bool> m_forced;
    bool m_dark = false, m_still = false;
};

} // namespace updraft::quick_style
