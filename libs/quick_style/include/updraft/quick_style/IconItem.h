// +--------------------------------------------------------------------------------------------------+
// | File:        IconItem.h                                                                          |
// | Description: A line icon in a colour.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"
#include "updraft/ui_style/Icons.h"

#include <QColor>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>
#include <QPainter>
#include <QQuickItem>

namespace updraft::quick_style
{

// A line icon in a colour. Decoration: what it means is said by the control it stands in.
class UPDRAFT_QUICK_STYLE_EXPORT IconItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(UIcon)
    Q_PROPERTY(Name name READ name WRITE setName NOTIFY changed FINAL)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY changed FINAL)
public:
    using G = ui_style::Glyph;

    enum Name
    {
        None = -1,
        Update = int(G::Update),
        Rollback = int(G::Rollback),
        Refresh = int(G::Refresh),
        Channel = int(G::Channel),
        Pause = int(G::Pause),
        Play = int(G::Play),
        Cancel = int(G::Cancel),
        Check = int(G::Check),
        Alert = int(G::Alert),
        Info = int(G::Info),
        Package = int(G::Package),
        Folder = int(G::Folder),
        Shield = int(G::Shield),
        Clock = int(G::Clock),
        Activity = int(G::Activity),
        Window = int(G::Window),
        Power = int(G::Power),
        Details = int(G::Details),
        Computer = int(G::Computer),
        Overview = int(G::Overview),
        Rollout = int(G::Rollout),
        Settings = int(G::Settings),
        More = int(G::More),
        Down = int(G::Down),
        Search = int(G::Search),
        Copy = int(G::Copy),
        Tick = int(G::Tick),
        Person = int(G::Person),
        Add = int(G::Add),
        Lock = int(G::Lock),
        Back = int(G::Back),
        Forward = int(G::Forward),
        Help = int(G::Help),
        Terminal = int(G::Terminal),
        Screen = int(G::Screen),
        Script = int(G::Script),
        Tag = int(G::Tag),
        Trash = int(G::Trash),
        Stop = int(G::Stop),
        Resume = int(G::Resume),
        Camera = int(G::Camera),
        Picture = int(G::Picture),
        Speaker = int(G::Speaker),
        SpeakerOff = int(G::SpeakerOff),
        Microphone = int(G::Microphone),
        MicrophoneOff = int(G::MicrophoneOff)
    };
    Q_ENUM(Name)
    explicit IconItem(QQuickItem* parent = nullptr);

    Name name() const { return m_name; }

    void setName(Name n);

    QColor color() const { return m_color; }

    void setColor(const QColor& c);
    void paint(QPainter* p) override;
signals:
    void changed();

private:
    Name m_name = None;
    QColor m_color;
};

} // namespace updraft::quick_style
