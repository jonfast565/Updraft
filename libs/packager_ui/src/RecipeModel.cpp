#include "updraft/packager_ui/RecipeModel.h"

#include "updraft/packager/FileName.h"
#include "updraft/packager/Platforms.h"

#include <QUrl>

#include <algorithm>
#include <map>

namespace updraft::packager_ui
{

using packager::Finding;
using packager::Platforms;
using packager::Recipe;
using Way = Recipe::Way;

namespace
{

QString qs(const std::string& s)
{
    return QString::fromStdString(s);
}

}

RecipeModel::RecipeModel(QObject* parent)
    : QObject(parent)
{
    setFinding({});
}

void RecipeModel::setFinding(const Finding& found)
{
    m_found = found;
    m_suggested = Recipe::suggest(found);
    m_name = qs(m_suggested.name);
    m_product = qs(m_suggested.product);
    m_version = qs(m_suggested.version);
    m_arguments = suggestedArguments();
    m_folder.clear();
    m_lastTime.clear();
    m_attended = m_suggested.attended;
    m_offer = m_suggested.offer;
    m_guessed = found.guessed && !m_suggested.version.empty();
    m_ownProduct = false;
    m_system = m_way = 0;
    m_starts = found.starters;

    if (m_starts.empty() && !m_suggested.start.empty())
    {
        m_starts = { m_suggested.start };
    }

    m_starts.insert(m_starts.begin(), std::string());
    m_start = int(std::max<std::ptrdiff_t>(0, std::ranges::find(m_starts, m_suggested.start) - m_starts.begin()));

    if (m_start == int(m_starts.size()))
    {
        m_start = 0;
    }

    refresh();
}

QString RecipeModel::suggestedArguments() const
{
    QStringList arguments;

    for (const std::string& a : m_suggested.arguments)
    {
        arguments << qs(a);
    }

    return arguments.join(u' ');
}

// ---- what is typed ----

void RecipeModel::setName(const QString& n)
{
    if (n == m_name)
    {
        return;
    }

    if (!m_ownProduct)
    {
        m_product = qs(packager::FileName::productId(n.toStdString()));
    }

    put(&m_name, n);
}

void RecipeModel::setProduct(const QString& p)
{
    if (p == m_product)
    {
        return;
    }

    m_ownProduct = true;
    put(&m_product, p);
}

void RecipeModel::setVersion(const QString& v)
{
    if (v == m_version)
    {
        return;
    }

    m_guessed = false;
    put(&m_version, v);
}

// ---- what is chosen ----

QStringList RecipeModel::systems() const
{
    QStringList out;

    for (const std::string& id : m_found.platforms)
    {
        out << qs(Platforms::title(id));
    }

    return out;
}

QStringList RecipeModel::ways() const
{
    static const std::map<Way, QString> names
    {
        {
            Way::Installer,
            tr("Installer to run")
        },
        {
            Way::Image,
            tr("Application")
        },
        {
            Way::Package,
            tr("Files to copy")
        },
        {
            Way::AsIs,
            tr("Finished package")
        }
    };

    QStringList out;

    for (const Way w : m_ways)
    {
        out << names.at(w);
    }

    return out;
}

QStringList RecipeModel::starts() const
{
    QStringList out;

    for (const std::string& s : m_starts)
    {
        out << (s.empty() ? tr("Nothing") : qs(s));
    }

    return out;
}

void RecipeModel::setSystem(int system)
{
    if (system == m_system)
    {
        return;
    }

    m_way = 0; // the likeliest there
    put(&m_system, system);
}

void RecipeModel::setSystem(const std::string& id)
{
    const auto it = std::ranges::find(m_found.platforms, id);
    if (it != m_found.platforms.end())
    {
        setSystem(int(it - m_found.platforms.begin()));
    }
}

// ---- what counts ----

bool RecipeModel::vendorsOwn() const
{
    return m_recipe.way == Way::Installer && !m_found.in(Finding::Kind::DiskImage) &&
           !m_found.in(Finding::Kind::OldArchive);
}

bool RecipeModel::takesStart() const
{
    return takesFolder() && m_found.in(Finding::Kind::Folder) && m_starts.size() > 1;
}

bool RecipeModel::takesArguments() const
{
    return vendorsOwn() || (takesFolder() && !m_recipe.start.empty());
}

bool RecipeModel::takesAttended() const
{
    return vendorsOwn() && !Platforms::old(m_recipe.platform);
}

QString RecipeModel::offerText() const
{
    const std::string where = takesFolder() ? Recipe::offeredIn(m_found, m_recipe.platform) : std::string();
    return where.empty() ? QString() : tr("Add to the %1").arg(qs(where));
}

Recipe RecipeModel::read(bool* open) const
{
    Recipe r;

    if (m_system >= 0 && m_system < int(m_found.platforms.size()))
    {
        r.platform = m_found.platforms[std::size_t(m_system)];
    }

    r.way = m_ways[std::size_t(std::clamp(m_way, 0, int(m_ways.size()) - 1))];
    r.name = m_name.trimmed().toStdString();
    r.product = m_product.trimmed().toStdString();
    r.version = m_version.trimmed().toStdString();

    if (r.way == Way::Package)
    {
        r.folder = m_folder.trimmed().toStdString();
        r.start = m_starts[std::size_t(std::clamp(m_start, 0, int(m_starts.size()) - 1))];
    }

    r.attended = r.way == Way::Installer && !Platforms::old(r.platform) && m_attended;
    r.offer = m_offer;

    if (r.way != Way::Installer && r.start.empty())
    {
        return r;
    }

    const auto arguments = Recipe::readArguments(m_arguments.toStdString());
    *open = !arguments;
    r.arguments = arguments.value_or(std::vector<std::string>());
    return r;
}

void RecipeModel::refresh()
{
    const std::string platform = m_system >= 0 && m_system < int(m_found.platforms.size())
                                     ? m_found.platforms[std::size_t(m_system)]
                                     : std::string();
    m_ways = Recipe::ways(m_found, platform);
    bool open = false;
    m_recipe = read(&open);
    judge(open);
    emit offered();
    emit changed();
}

QString RecipeModel::title(Field f)
{
    static const QStringList names
    {
        tr("Name"), tr("ID"), tr("Version"), tr("System"), tr("Arguments"), tr("Install in"), tr("Then run")
    };

    return names.value(f);
}

// A field that is still empty is asked for quietly; what is wrong in one is said as a problem.
void RecipeModel::judge(bool open)
{
    static const std::map<Recipe::Field, Field> fields
    {
        {
            Recipe::Field::Name,
            Name
        },
        {
            Recipe::Field::Product,
            Product
        },
        {
            Recipe::Field::Version,
            Version
        },
        {
            Recipe::Field::Platform,
            System
        },
        {
            Recipe::Field::Arguments,
            Arguments
        },
        {
            Recipe::Field::Folder,
            Folder
        },
        {
            Recipe::Field::Start,
            Start
        }
    };

    m_problems = m_hints = QStringList(Fields, QString());
    m_missing.clear();

    if (m_guessed)
    {
        m_hints[Version] = tr("From its name");
    }

    const auto say = [this](Field f, const QString& text)
    {
        const bool empty = (f == Name && m_name.trimmed().isEmpty()) ||
                           (f == Product && m_product.trimmed().isEmpty()) ||
                           (f == Version && m_version.trimmed().isEmpty());
        (empty ? m_hints : m_problems)[f] = text;

        if (m_missing.isEmpty())
        {
            m_missing = tr("%1: %2").arg(title(f), text);
        }
    };

    for (const auto& p : m_recipe.problems(m_found))
    {
        say(fields.at(p.field), qs(p.text));
    }

    if (open)
    {
        say(Arguments, tr("Close the quotation mark"));
    }
}

// ---- from one version to the next ----

QString RecipeModel::appKey() const
{
    if (m_suggested.product.empty())
    {
        return {};
    }

    const QByteArray company = QUrl::toPercentEncoding(qs(m_found.company)); // "setup" alone could be anyone's
    return qs(m_suggested.product) + u'~' + QString::fromLatin1(company);
}

QVariantMap RecipeModel::corrections() const
{
    QVariantMap out;
    const auto keep = [&out](const char* what, const QString& now, const QString& suggested)
    {
        if (now != suggested)
        {
            out[QLatin1String(what)] = now;
        }
    };

    keep("name", m_name.trimmed(), qs(m_suggested.name));
    keep("product", m_product.trimmed(), qs(m_suggested.product));

    if (takesArguments())
    {
        keep("arguments", m_arguments.trimmed(), suggestedArguments());
    }

    if (takesAttended() && m_attended != m_suggested.attended)
    {
        out[QStringLiteral("attended")] = m_attended;
    }

    return out;
}

void RecipeModel::correct(const QVariantMap& last)
{
    QStringList what;
    const auto fill = [&](const char* key, bool counts, QString* field, const QString& title)
    {
        const QString v = last.value(QLatin1String(key)).toString();

        if (!counts || !last.contains(QLatin1String(key)) || v == *field)
        {
            return;
        }

        *field = v;
        what << title;
    };

    fill("name", !fixed(), &m_name, tr("name"));
    fill("product", !fixed(), &m_product, tr("ID"));
    m_ownProduct = m_ownProduct || what.contains(tr("ID"));
    fill("arguments", takesArguments(), &m_arguments, tr("arguments"));

    const bool attended = last.value(QStringLiteral("attended")).toBool();
    if (last.contains(QStringLiteral("attended")) && takesAttended() && attended != m_attended)
    {
        m_attended = attended;
        what << tr("who clicks");
    }

    m_lastTime = what.isEmpty() ? QString() : tr("As last time: %1.").arg(what.join(QStringLiteral(", ")));
    refresh();
}

} // namespace updraft::packager_ui
