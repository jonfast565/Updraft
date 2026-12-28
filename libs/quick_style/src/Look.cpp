#include "updraft/quick_style/Look.h"

#include <QColorDialog>
#include <QRegularExpression>

#include <algorithm>

namespace updraft::quick_style
{

Look::Look(QObject* parent)
    : QObject(parent),
      m_texts(standards())
{}

QStringList Look::standards()
{
    return
    {
        Palette::standardMain(false).name(), Palette::standardGray(false).name(), Palette::standardMain(true).name(),
        Palette::standardGray(true).name()
    };
}

QColor Look::read(const QString& text)
{
    static const QRegularExpression six(QStringLiteral("^#?([0-9a-fA-F]{6})$"));
    const auto match = six.match(text.trimmed());

    return match.hasMatch() ? QColor(u'#' + match.captured(1)) : QColor();
}

Palette Look::palette(bool dark) const
{
    return Palette(dark, read(m_texts[dark ? Theme::DarkMain : Theme::LightMain]),
                   read(m_texts[dark ? Theme::DarkGray : Theme::LightGray]));
}

QStringList Look::problems() const
{
    QStringList out;

    for (const QString& t : m_texts)
    {
        out << (read(t).isValid() ? QString() : tr("Six digits, such as #2356d8"));
    }

    return out;
}

QStringList Look::hints() const
{
    const Palette palette = light();
    const Palette otherPalette = dark();
    const QList<QColor> used{ palette.accent, palette.muted, otherPalette.accent, otherPalette.muted };
    QStringList out;

    for (int i = 0; i < used.size(); ++i)
    {
        const QColor color = read(m_texts[i]);

        out << (!color.isValid() || color == used[i] ? QString() : tr("Hard to read: %1 is used").arg(used[i].name()));
    }

    return out;
}

bool Look::ready() const
{
    const auto matches = [](const QString& t)
    {
        return read(t).isValid();
    };

    return std::ranges::all_of(m_texts, matches);
}

void Look::begin()
{
    m_texts = standards();

    for (int i = 0; i < m_texts.size(); ++i)
    {
        if (const QColor color = Theme::instance()->chosen(i); color.isValid())
        {
            m_texts[i] = color.name();
        }
    }

    emit changed();
}

void Look::set(int slot, const QString& text)
{
    if (slot < 0 || slot >= m_texts.size() || m_texts[slot] == text)
    {
        return;
    }

    m_texts[slot] = text;
    emit changed();
}

void Look::reset()
{
    m_texts = standards();
    emit changed();
}

void Look::pick(int slot)
{
    if (slot < 0 || slot >= m_texts.size())
    {
        return;
    }

    auto* qColorDialog = new QColorDialog(read(m_texts[slot]));

    qColorDialog->setAttribute(Qt::WA_DeleteOnClose);
    qColorDialog->setWindowTitle(tr("Color"));

    auto onColorSelected = [this, slot](const QColor& c)
    {
        set(slot, c.name());
    };

    connect(qColorDialog, &QColorDialog::colorSelected, this, std::move(onColorSelected));
    connect(this, &QObject::destroyed, qColorDialog, &QObject::deleteLater);
    qColorDialog->open();
}

void Look::save() const
{
    if (!ready())
    {
        return;
    }

    const QStringList usual = standards();
    QList<QColor> out;

    for (int i = 0; i < m_texts.size(); ++i)
    {
        out << (read(m_texts[i]) == QColor(usual[i]) ? QColor()
                                                     : read(m_texts[i])); // so that a later standard is followed
    }

    Theme::instance()->choose(out);
}

QStringList Look::choices(int slot) const
{
    static const QList<QStringList> some
    {
        {
            "#2356d8",
            "#0b7285",
            "#2b7a3d",
            "#7048c6",
            "#a83279",
            "#8f4a00"
        },
        {
            "#4c5c74",
            "#5c5c5c",
            "#6b5a4b",
            "#4a6152"
        },
        {
            "#8db4ff",
            "#66d0e0",
            "#7bd58c",
            "#bda4ff",
            "#f09ac8",
            "#f0b35c"
        },
        {
            "#a3b2cb",
            "#b4b4b4",
            "#c4b4a4",
            "#a4bdac"
        }
    };

    return some.value(slot);
}

QString Look::nameOf(int slot, int choice) const
{
    static const QStringList mains{ tr("Blue"), tr("Teal"), tr("Green"), tr("Violet"), tr("Plum"), tr("Amber") };
    static const QStringList grays{ tr("Blue gray"), tr("Neutral gray"), tr("Warm gray"), tr("Green gray") };

    return (slot % 2 ? grays : mains).value(choice);
}

} // namespace updraft::quick_style
