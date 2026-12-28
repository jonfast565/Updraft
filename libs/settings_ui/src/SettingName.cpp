#include "updraft/settings_ui/SettingName.h"

#include "updraft/settings/SettingWords.h"

#include <QLocale>

namespace updraft::settings_ui
{

using settings::SettingWords;

SettingName::Words SettingName::of(const std::string& path)
{
    const auto words = SettingWords::of(path);

    return { QString::fromStdString(words.section), QString::fromStdString(words.name) };
}

QString SettingName::value(const SettingsSchema::Entry& e, const base::Json& v)
{
    if (e.type == SettingsSchema::Type::Number && !v.isNull())
    {
        return QLocale().toString(qlonglong(v.asInt()));
    }

    if (e.type == SettingsSchema::Type::Choice && v.isString())
    {
        return QString::fromStdString(SettingWords::choice(e.path, v.asString()));
    }

    return QString::fromStdString(SettingWords::value(e, v));
}

} // namespace updraft::settings_ui
