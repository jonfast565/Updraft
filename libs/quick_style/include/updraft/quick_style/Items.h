#pragma once
#include "updraft/quick_style/Export.h"
#include "updraft/ui_style/Icons.h"

#include <QColor>
#include <QPainterPath>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace updraft::quick_style {

// A line icon in a colour. Decoration: what it means is said by the control it stands in.
class UPDRAFT_QUICK_STYLE_EXPORT IconItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(UIcon)
    Q_PROPERTY(Name name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY changed FINAL)
public:
    using G = ui_style::Glyph;
    enum Name {
        None = -1, Update = int(G::Update), Rollback = int(G::Rollback), Refresh = int(G::Refresh), Channel = int(G::Channel), Pause = int(G::Pause),
        Play = int(G::Play), Cancel = int(G::Cancel), Check = int(G::Check), Alert = int(G::Alert), Info = int(G::Info), Package = int(G::Package),
        Folder = int(G::Folder), Shield = int(G::Shield), Clock = int(G::Clock), Activity = int(G::Activity), Window = int(G::Window), Power = int(G::Power),
        Details = int(G::Details), Computer = int(G::Computer), Overview = int(G::Overview), Rollout = int(G::Rollout), Settings = int(G::Settings),
        More = int(G::More), Down = int(G::Down), Search = int(G::Search), Copy = int(G::Copy)
    };
    Q_ENUM(Name)
    explicit IconItem(QQuickItem *parent = nullptr);
    Name name() const { return m_name; }
    void setName(Name n);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    void paint(QPainter *p) override;
signals:
    void changed();
private:
    Name m_name = None;
    QColor m_color;
};

// The mark of the app.
class UPDRAFT_QUICK_STYLE_EXPORT BrandItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(UBrand)
public:
    explicit BrandItem(QQuickItem *parent = nullptr) : QQuickPaintedItem(parent) { setImplicitSize(32, 32); }
    void paint(QPainter *p) override;
};

// How far something is, as a ring.
class UPDRAFT_QUICK_STYLE_EXPORT RingItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(URing)
    Q_PROPERTY(double value READ value WRITE setValue NOTIFY changed FINAL)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY changed FINAL)
    Q_PROPERTY(QColor track READ track WRITE setTrack NOTIFY changed FINAL)
public:
    explicit RingItem(QQuickItem *parent = nullptr);
    double value() const { return m_value; }
    void setValue(double v);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    QColor track() const { return m_track; }
    void setTrack(const QColor &c);
    void paint(QPainter *p) override;
signals:
    void changed();
private:
    double m_value = 0;
    QColor m_color, m_track;
};

// The way from the installed version to the next one, drawn as the air currents of the mark: it rises to a newer
// version, sinks to an older one and is level when there is nowhere to go. It fills while the install runs.
class UPDRAFT_QUICK_STYLE_EXPORT LiftItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(ULift)
    Q_PROPERTY(int rise READ rise WRITE setRise NOTIFY changed FINAL)            // 1 up, 0 level, -1 down
    Q_PROPERTY(double value READ value WRITE setValue NOTIFY changed FINAL)      // 0..1 while it runs, below 0 when it does not
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY changed FINAL)
    Q_PROPERTY(QColor track READ track WRITE setTrack NOTIFY changed FINAL)
public:
    explicit LiftItem(QQuickItem *parent = nullptr);
    int rise() const { return m_rise; }
    void setRise(int r);
    double value() const { return m_value; }
    void setValue(double v);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    QColor track() const { return m_track; }
    void setTrack(const QColor &c);
    void paint(QPainter *p) override;
signals:
    void changed();
private:
    QPainterPath current(double shift) const;
    int m_rise = 0;
    double m_value = -1;
    QColor m_color, m_track;
};

} // namespace updraft::quick_style
