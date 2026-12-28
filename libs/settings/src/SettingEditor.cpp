#include "updraft/settings/SettingEditor.h"

#include "updraft/base/Text.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingCheck.h"
#include "updraft/settings/SettingWords.h"

#include <algorithm>

namespace updraft::settings
{

using base::Json;
using base::Text;
using Type = SettingsSchema::Type;

SettingEditor::SettingEditor(const Entry& entry, const Json& now, SettingShape::For whom)
    : m_entry(&entry),
      m_shape(entry.type == Type::Object ? SettingShape::of(entry.path, whom) : nullptr),
      m_whom(whom)
{
    const auto* local = LocalSettings::find(entry.path);

    m_secret = local && local->secret;
    m_set = m_secret && !now.isNull();

    if (m_secret)
    {
        return;
    }

    m_text = entry.type == Type::Number && now.integer() ? std::to_string(*now.integer()) : now.asString();

    if (entry.type == Type::Flag && now.isBool())
    {
        m_option = now.asBool() ? 0 : 1;
    }

    if (entry.type == Type::Choice)
    {
        const auto all = options();
        const auto it = std::find(all.begin(), all.end(), now.asString());

        m_option = it == all.end() ? -1 : int(it - all.begin());
    }

    if (entry.type == Type::Texts)
    {
        m_names = textsIn(now);
    }

    if (m_shape)
    {
        fillItems(now);
    }
}

std::vector<std::string> SettingEditor::textsIn(const Json& list)
{
    std::vector<std::string> texts;

    for (const Json& one : list.array())
    {
        if (one.isString())
        {
            texts.push_back(one.asString());
        }
    }

    return texts;
}

void SettingEditor::fillItems(const Json& now)
{
    if (m_shape->layout == SettingShape::One)
    {
        m_items.push_back({ m_next++, {}, now.isNull() ? m_shape->fresh : now, {}, now });
    }

    if (m_shape->layout == SettingShape::List)
    {
        for (const Json& one : now.array())
        {
            m_items.push_back({ m_next++, {}, one, {}, one });
        }
    }

    if (m_shape->layout == SettingShape::Named)
    {
        for (const auto& [name, one] : now.object())
        {
            m_items.push_back({ m_next++, name, one, {}, one });
        }
    }

    m_at = m_items.empty() ? 0 : m_items.front().id;
}

SettingEditor::Kind SettingEditor::kind() const
{
    if (!m_entry)
    {
        return Kind::Options;
    }

    switch (m_entry->type)
    {
    case Type::Flag:
    case Type::Choice:
        return Kind::Options;
    case Type::Number:
    case Type::Text:
        return m_secret ? Kind::Secret : Kind::Text;
    case Type::Texts:
        return Kind::Names;
    case Type::Object:
        break;
    }

    return m_secret ? Kind::File : Kind::Parts;
}

std::string SettingEditor::hint() const
{
    if (!m_entry)
    {
        return {};
    }

    const std::string more = SettingCheck::hint(m_entry->path, m_whom);

    return m_entry->type == Type::Number && more.empty()
               ? std::to_string(m_entry->least) + " to " + std::to_string(m_entry->most) + "."
               : more;
}

std::vector<std::string> SettingEditor::options() const
{
    if (!m_entry)
    {
        return {};
    }

    if (m_entry->type == Type::Flag)
    {
        return { "On", "Off" };
    }

    return m_entry->type == Type::Choice ? SettingCheck::choices(*m_entry, m_whom) : std::vector<std::string>();
}

std::vector<std::string> SettingEditor::optionWords() const
{
    std::vector<std::string> words = options();

    for (std::string& w : words)
    {
        w = SettingWords::choice(m_entry->path, w);
    }

    return words;
}

void SettingEditor::setOption(int option)
{
    if (option >= 0 && option < int(options().size()))
    {
        m_option = option;
    }
}

std::string SettingEditor::numberProblem(const std::string& text) const
{
    std::int64_t n = 0;

    return Text::toInt64(text, &n) && n >= m_entry->least && n <= m_entry->most
               ? std::string()
               : "A number from " + std::to_string(m_entry->least) + " to " + std::to_string(m_entry->most) + ".";
}

std::string SettingEditor::problem() const
{
    const std::string one = Text::trimmed(m_text);

    if (!m_entry || (kind() != Kind::Text && kind() != Kind::Secret) || one.empty())
    {
        return {};
    }

    if (m_entry->type == Type::Number)
    {
        return numberProblem(one);
    }

    if (!SettingsSchema::valueProblem(*m_entry, Json(one)).empty())
    {
        return "One line of at most " + std::to_string(m_entry->most) + " characters.";
    }

    return SettingCheck::text(m_entry->path, one, m_whom);
}

std::string SettingEditor::take(std::string_view file)
{
    const auto parsed = Json::parse(file);

    if (!parsed || !parsed->isObject() || parsed->size() == 0)
    {
        return "That is no settings file of Updraft.";
    }

    m_file = *parsed;
    return {};
}

const SettingEditor::Item* SettingEditor::current() const
{
    const auto hasId = [this](const Item& i)
    {
        return i.id == m_at;
    };

    const auto it = std::find_if(m_items.begin(), m_items.end(), hasId);

    return it == m_items.end() ? nullptr : &*it;
}

std::string SettingEditor::typed(const Item& i, const SettingPart& p)
{
    const auto it = i.typed.find(p.key);

    return it == i.typed.end() ? p.read(i.value) : it->second;
}

std::string SettingEditor::title(const Item& i) const
{
    const std::string name = m_shape->layout == SettingShape::Named ? i.name : i.value["name"].asString();

    return name.empty() ? "New" : name;
}

std::string SettingEditor::nameProblem(const Item& i) const
{
    if (!m_shape || m_shape->layout != SettingShape::Named || i.name.empty())
    {
        return {};
    }

    if (const std::string why = m_shape->nameProblem(i.name); !why.empty())
    {
        return why;
    }

    const auto hasName = [&](const Item& o)
    {
        return o.name == i.name;
    };

    return std::count_if(m_items.begin(), m_items.end(), hasName) > 1 ? "That name is there already." : "";
}

std::string SettingEditor::itemProblem(const Item& i, bool missing) const
{
    if (const std::string why = nameProblem(i); !why.empty())
    {
        return "Name: " + why;
    }

    if (missing && m_shape->layout == SettingShape::Named && i.name.empty())
    {
        return "Fill in: Name";
    }

    for (const SettingPart& p : m_shape->parts)
    {
        if (!has(i, p))
        {
            continue;
        }

        const std::string now = typed(i, p);

        if (const std::string why = p.problem(now); !why.empty())
        {
            return p.label + ": " + why;
        }

        if (missing && p.needed && Text::trimmed(now).empty() && !p.isSet(i.value))
        {
            return "Fill in: " + p.label;
        }
    }

    return {};
}

std::vector<SettingEditor::Row> SettingEditor::rows() const
{
    std::vector<Row> out;

    for (const Item& i : m_items)
    {
        const std::string wrong = itemProblem(i, false);
        const std::string open = itemProblem(i, true);

        out.push_back(
        {
            i.id, title(i), !open.empty() ? open : m_shape->words(i.value),
            !wrong.empty() ? State::Wrong
            : open.empty() ? State::Good
                           : State::Open
        });
    }

    return out;
}

std::vector<SettingEditor::Field> SettingEditor::fields() const
{
    std::vector<Field> out;
    const Item* now = current();

    if (!now)
    {
        return out;
    }

    if (m_shape->layout == SettingShape::Named)
    {
        out.push_back({ kName, "Name", SettingPart::Text, now->name, nameProblem(*now), {}, {} });
    }

    for (const SettingPart& p : m_shape->parts)
    {
        if (!has(*now, p))
        {
            continue;
        }

        const std::string text = typed(*now, p);
        std::int64_t choice = 0;

        if (p.kind == SettingPart::Choice)
        {
            Text::toInt64(text, &choice);
        }

        out.push_back(
        {
            p.key.empty() ? kValue : p.key, p.label, p.kind, text, p.problem(text), p.hint, p.choices, int(choice),
            p.kind == SettingPart::Secret && p.isSet(now->value), p.file
        });
    }

    return out;
}

bool SettingEditor::setPart(const std::string& key, const std::string& text)
{
    Item* item = current();

    if (!item)
    {
        return false;
    }

    if (key == kName)
    {
        const std::string name = Text::trimmed(text);
        const bool other = name != item->name;

        item->name = name;
        return other;
    }

    const std::string of = key == kValue ? "" : key;

    const auto matches = [&](const SettingPart& one)
    {
        return one.key == of && has(*item, one);
    };

    const auto found = std::find_if(m_shape->parts.begin(), m_shape->parts.end(), matches);

    if (found == m_shape->parts.end() || typed(*item, *found) == text)
    {
        return false;
    }

    if (found->pick)
    {
        item->typed.clear(); // other fields from here on
    }
    else
    {
        item->typed[of] = text;
    }

    if (found->kind == SettingPart::Secret && Text::trimmed(text).empty())
    {
        SettingsSchema::set(&item->value, of, SettingsSchema::at(item->was, of)); // typed and deleted: as it was
    }
    else
    {
        found->write(&item->value, text);
    }

    return true;
}

bool SettingEditor::setDay(const std::string& key, const std::string& day, bool on)
{
    const auto all = fields();

    const auto hasKey = [&](const Field& one)
    {
        return one.key == key;
    };

    const auto found = std::find_if(all.begin(), all.end(), hasKey);

    if (found == all.end())
    {
        return false;
    }

    const auto now = Text::split(found->text, ' ');
    std::vector<std::string> next;

    for (const char* d : { "mon", "tue", "wed", "thu", "fri", "sat", "sun" })
    {
        if (d == day ? on : std::find(now.begin(), now.end(), d) != now.end())
        {
            next.emplace_back(d);
        }
    }

    return setPart(key, Text::join(next, " "));
}

std::string SettingEditor::whyNotAdd() const
{
    return listed() && m_shape->most > 0 && int(m_items.size()) >= m_shape->most
               ? "At most " + std::to_string(m_shape->most) + "."
               : std::string();
}

bool SettingEditor::add()
{
    if (!listed() || !whyNotAdd().empty())
    {
        return false;
    }

    m_items.push_back({ m_next, {}, m_shape->fresh, {}, {} });
    m_at = m_next++;
    return true;
}

bool SettingEditor::remove()
{
    const Item* now = current();

    if (!listed() || !now)
    {
        return false;
    }

    const auto row = std::size_t(now - m_items.data());

    m_items.erase(m_items.begin() + std::ptrdiff_t(row));
    m_at = m_items.empty() ? 0 : m_items[std::min(row, m_items.size() - 1)].id;
    return true;
}

std::string SettingEditor::kept() const
{
    const Item* now = current();

    if (!now || !now->value.isObject())
    {
        return {};
    }

    std::vector<std::string> more;

    for (const auto& [key, value] : now->value.object())
    {
        const auto matches = [&](const SettingPart& p)
        {
            return p.key == key || p.key.starts_with(key + '.');
        };

        if (std::none_of(m_shape->parts.begin(), m_shape->parts.end(), matches))
        {
            more.push_back(key);
        }
    }

    return Text::join(more, ", ");
}

Json SettingEditor::items() const
{
    if (!m_shape || (!listed() && m_items.empty()))
    {
        return {};
    }

    if (m_shape->layout == SettingShape::One)
    {
        return m_items.front().value;
    }

    if (m_shape->layout == SettingShape::List)
    {
        Json all = Json::Array{};

        for (const Item& i : m_items)
        {
            all.push(i.value);
        }

        return all;
    }

    Json::Object all;

    for (const Item& i : m_items)
    {
        all[i.name] = i.value;
    }

    return Json(std::move(all));
}

Json SettingEditor::built() const
{
    if (!m_entry)
    {
        return {};
    }

    const std::string one = Text::trimmed(m_text);
    std::int64_t n = 0;
    switch (m_entry->type)
    {
    case Type::Flag:
        return m_option < 0 ? Json() : Json(m_option == 0);
    case Type::Choice:
        return m_option < 0 ? Json() : Json(options()[std::size_t(m_option)]);
    case Type::Number:
        return Text::toInt64(one, &n) ? Json(n) : Json();
    case Type::Text:
        return one.empty() ? Json() : Json(one);
    case Type::Texts:
    {
        Json all = Json::Array{};

        for (const std::string& name : m_names)
        {
            all.push(name);
        }

        return all;
    }
    case Type::Object:
        break;
    }

    return m_secret ? m_file : items();
}

std::string SettingEditor::firstItemProblem() const
{
    if (!m_shape)
    {
        return {};
    }

    for (const Item& item : m_items)
    {
        if (const std::string why = itemProblem(item, true); !why.empty())
        {
            return listed() ? title(item) + ". " + why : why;
        }
    }

    return {};
}

std::string SettingEditor::whyNot() const
{
    if (!m_entry)
    {
        return "Choose a setting.";
    }

    const Kind shownAs = kind();

    if (shownAs == Kind::Options && m_option < 0)
    {
        return "Choose one.";
    }

    if ((shownAs == Kind::Text || shownAs == Kind::Secret) && Text::trimmed(m_text).empty())
    {
        return "Fill it in.";
    }

    if (shownAs == Kind::File && m_file.isNull())
    {
        return "Choose a file.";
    }

    if (const std::string why = problem(); !why.empty())
    {
        return why;
    }

    if (const std::string why = firstItemProblem(); !why.empty())
    {
        return why;
    }

    const Json json = built();

    if (!SettingsSchema::valueProblem(*m_entry, json).empty())
    {
        return "It would not be taken like this.";
    }

    return SettingCheck::value(m_entry->path, json, m_whom);
}

Json SettingEditor::value() const
{
    return whyNot().empty() ? built() : Json();
}

} // namespace updraft::settings
