#include "updraft/quick_style/Theme.h"

#include "updraft/base/BuildVersion.h"

#include "updraft/quick_style/Look.h"
#include "updraft/quick_style/Motion.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QSettings>
#include <QStyleHints>

#include <utility>

namespace updraft::quick_style
{

Theme::Theme(QObject* parent)
    : QObject(parent)
{
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Theme::follow);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this,
            &Theme::follow); // less movement may have been asked for meanwhile
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &Theme::load);
    follow();
}

Theme::Theme(const Theme* shared, const QColor& main, QObject* parent)
    : QObject(parent)
{
    auto onChanged = [this, shared, main]
    {
        mirror(*shared, main);
    };

    connect(shared, &Theme::changed, this, std::move(onChanged));
    mirror(*shared, main);
}

Theme::~Theme() = default;

void Theme::mirror(const Theme& shared, const QColor& main)
{
    m_dark = shared.m_dark;
    m_still = shared.m_still;
    m_day = Palette(false, main, shared.m_chosen[LightGray]);
    m_night = Palette(true, main, shared.m_chosen[DarkGray]);
    emit changed();
}

void Theme::brand(QQmlEngine* engine, const QColor& main)
{
    if (main.isValid())
    {
        new Theme(instance(), main, engine);
    }
}

std::unique_ptr<QSettings> Theme::sharedSettings()
{
    return std::make_unique<QSettings>(QStringLiteral("Updraft"), QStringLiteral("Look"));
}

void Theme::keepIn(std::unique_ptr<QSettings> settings)
{
    m_settings = std::move(settings);
    load();
}

static constexpr const char* kKeys[] = { "light/main", "light/gray", "dark/main", "dark/gray" }; // by Slot

void Theme::load()
{
    if (!m_settings)
    {
        return;
    }

    m_settings->sync(); // the other app may have changed them

    QList<QColor> out;

    for (const char* key : kKeys)
    {
        out << Look::read(m_settings->value(key).toString());
    }

    use(out);
}

void Theme::choose(const QList<QColor>& colours)
{
    use(colours);

    if (!m_settings)
    {
        return;
    }

    for (int i = 0; i < Slots; ++i)
    {
        m_chosen[i].isValid() ? m_settings->setValue(kKeys[i], m_chosen[i].name()) : m_settings->remove(kKeys[i]);
    }

    m_settings->sync();
}

void Theme::use(const QList<QColor>& colours)
{
    if (colours.size() != Slots || colours == m_chosen)
    {
        return;
    }

    m_chosen = colours;
    m_day = Palette(false, colours[LightMain], colours[LightGray]);
    m_night = Palette(true, colours[DarkMain], colours[DarkGray]);
    emit changed();
}

Theme* Theme::instance()
{
    static Theme* theme = new Theme(qGuiApp);

    return theme;
}

Theme* Theme::create(QQmlEngine* engine, QJSEngine*)
{
    auto* own = engine ? engine->findChild<Theme*>(Qt::FindDirectChildrenOnly) : nullptr;
    Theme* theme = own ? own : instance();

    QJSEngine::setObjectOwnership(theme, QJSEngine::CppOwnership); // engines come and go
    return theme;
}

void Theme::force(std::optional<bool> dark)
{
    m_forced = dark;
    follow();
}

void Theme::follow()
{
    const bool dark = m_forced.value_or(QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    const bool still = Motion::reduced();

    if (dark == m_dark && still == m_still)
    {
        return;
    }

    m_dark = dark;
    m_still = still;
    emit changed();
}

QColor Theme::hover() const
{
    QColor color = ink();

    color.setAlphaF(m_dark ? 0.08f : 0.06f);
    return color;
}

// In the order of ui_style::Tone: none, neutral, accent, success, warning, danger.
QList<QColor> Theme::tones() const
{
    return { ink(), muted(), accent(), pick(0x0b6b4b, 0x5fd6a5), pick(0x8f4a00, 0xf5be62), pick(0xb1283a, 0xff9aa5) };
}

// Black and white are the page's own letters, so that neither is lost on it.
QList<QColor> Theme::terminal() const
{
    return
    {
        ink(), pick(0xb1283a, 0xff9aa5), pick(0x0b6b4b, 0x5fd6a5), pick(0x8f4a00, 0xf5be62), pick(0x1f4fc4, 0x8fb4ff),
        pick(0x8a2a8f, 0xe3a1ea), pick(0x0b6478, 0x70d2e6), ink()
    };
}

QList<QColor> Theme::tints() const
{
    return
    {
        page(), now().quiet, now().soft, pick(0xd8f2e6, 0x1d4540), pick(0xfdebd0, 0x4a3b2a), pick(0xfde0e3, 0x4f2c3d)
    };
}

// Of a tile: its frame and its letter, on a page.
QList<QColor> Theme::hues() const
{
    return
    {
        pick(0x2356d8, 0x8db4ff), pick(0x0b7285, 0x66d0e0), pick(0x7048c6, 0xbda4ff), pick(0xb0413e, 0xff9f9a),
        pick(0x2b7a3d, 0x7bd58c), pick(0x9c5a00, 0xf0b35c)
    };
}

int Theme::hueOf(const QString& name)
{
    uint sum = 7; // not qHash: that differs from run to run

    for (const QChar c : name)
    {
        sum = sum * 31 + c.unicode();
    }

    return int(sum % kHues);
}

QString Theme::version()
{
    return QString::fromLatin1(base::BuildVersion::text());
}

// The system's fixed-width font, if its name leads back to it: macOS hides that name, and QML asks by name.
QString Theme::mono()
{
    static const QString family = []
    {
        QStringList names{ QFontDatabase::systemFont(QFontDatabase::FixedFont).family() };

        names << QStringLiteral("Menlo") << QStringLiteral("Consolas") << QStringLiteral("DejaVu Sans Mono")
              << QStringLiteral("Courier New");

        for (const QString& name : std::as_const(names))
        {
            if (QFontInfo(QFont(name)).fixedPitch())
            {
                return name;
            }
        }

        return names.first();
    }();

    return family;
}

} // namespace updraft::quick_style
