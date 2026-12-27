#include "Splitter.h"

#include "BodyMover.h"
#include "ClassBody.h"
#include "TokenReader.h"
#include "Words.h"

#include <algorithm>
#include <cctype>

namespace conventions {

namespace {

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

// "tst_script_runner" -> "ScriptRunner"
std::string camel(const std::string &stem)
{
    std::string out;
    bool up = true;
    for (const char c : stem.starts_with("tst_") ? stem.substr(4) : stem) {
        if (c == '_') {
            up = true;
            continue;
        }
        out += up ? char(std::toupper(static_cast<unsigned char>(c))) : c;
        up = false;
    }
    return out;
}

std::string qualified(const Item &item)
{
    std::string name;
    for (const std::string &space : item.namespaces) {
        name += space.empty() ? "" : space + "::";
    }
    return name + item.name;
}

std::string inFolder(const SourceFile &file, const std::string &name)
{
    return file.folder() + "/" + name;
}

std::string extension(const SourceFile &file)
{
    return file.path().substr(file.path().rfind('.'));
}

bool isAlias(const Item &item)
{
    return item.kind == ItemKind::Loose && !item.isDeclaration &&
           (item.text.find("using ") != std::string::npos || item.text.find("typedef ") != std::string::npos ||
            item.text.find("namespace ") != std::string::npos) &&
           item.words.count(item.name) &&
           (item.words.count("using") || item.words.count("typedef") || item.words.count("namespace"));
}

// extern char **environ;
bool isExternal(const Item &item)
{
    return item.kind == ItemKind::Loose && item.owner.empty() && item.words.count("extern");
}

bool isOwnType(const Item &item)
{
    const bool standard = !item.namespaces.empty() && item.namespaces.front() == "std";
    return item.kind == ItemKind::Type && item.owner.empty() && !standard;
}

bool isInclude(const Item &item)
{
    return item.kind == ItemKind::Directive && (item.name == "include" || item.name == "import");
}

// UPDRAFT_CASE(TstAgent, startsAtNight)
bool isCase(const Item &item)
{
    return item.words.count("UPDRAFT_CASE") || item.words.count("UPDRAFT_DATA_CASE");
}

// Where the function begins after template <...>
std::size_t afterTemplate(const std::string &text, std::size_t start)
{
    if (text.compare(start, 8, "template") != 0) {
        return start;
    }
    int depth = 0;
    for (std::size_t i = text.find('<', start); i < text.size(); ++i) {
        depth += text[i] == '<' ? 1 : text[i] == '>' ? -1 : 0;
        if (depth == 0) {
            return text.find_first_not_of(" \n", i + 1);
        }
    }
    return start;
}

// Behind its comments and template <...>
std::size_t startOfCode(const std::string &text)
{
    std::size_t start = text.find_first_not_of(" \n");
    while (text.compare(start, 2, "//") == 0) {
        start = text.find_first_not_of(" \n", text.find('\n', start));
    }
    return afterTemplate(text, start);
}

bool isHelper(const Item &item)
{
    return item.owner.empty() && (item.kind == ItemKind::Function || item.kind == ItemKind::Loose) && !isAlias(item) &&
           !isExternal(item);
}

} // namespace

Splitter::Splitter(const Project &project, const Settings &settings) : m_project(project), m_settings(settings)
{
    collectNames();
    for (const SourceFile &file : project.files()) {
        if (!file.problem().empty()) {
            m_problems.push_back(file.path() + ":" + file.problem());
        } else if (file.isHeader()) {
            splitHeader(file);
        } else {
            splitSource(file);
        }
    }
}

void Splitter::collectNames()
{
    for (const SourceFile &file : m_project.files()) {
        for (const Item &item : file.items()) {
            if (isOwnType(item)) {
                m_types.insert(item.name);
                m_members[item.name].merge(Words::members(item.text));
                m_files[lower(inFolder(file, item.name))].insert(file.path());
                m_qualified[qualified(item)].insert(file.path());
            }
        }
    }
}

void Splitter::splitHeader(const SourceFile &file)
{
    Plan plan{&file, file.items(), {}, {}};
    plan.places.resize(plan.items.size());
    std::vector<std::string> types;
    bool hasFunctions = false;
    for (const Item &item : plan.items) {
        if (isOwnType(item) && std::find(types.begin(), types.end(), item.name) == types.end()) {
            types.push_back(item.name);
        }
        hasFunctions = hasFunctions || (isHelper(item) && item.isDeclaration);
    }
    const bool stays = m_settings.keepApart.count(file.path()) > 0;
    const bool fits = stays || types.empty() || (types.size() == 1 && (types[0] == file.stem() || hasFunctions));
    if (fits) {
        Draft &draft = m_drafts[file.path()];
        draft.text = file.text();
        for (const Item &item : plan.items) {
            draft.add(file.path(), item);
        }
        return;
    }
    // From the end: what comes later is what uses it, and has its place already.
    for (std::size_t i = plan.items.size(); i-- > 0;) {
        const Item &item = plan.items[i];
        if (isOwnType(item)) {
            plan.places[i] = {inFolder(file, item.name) + ".h"};
            continue;
        }
        if (isInclude(item) || item.kind == ItemKind::Forward) {
            continue;
        }
        if (isMacroOver(plan, i, types)) {
            plan.places[i] = {file.path()};
            continue;
        }
        const std::string owner = classOf(item);
        if (std::find(types.begin(), types.end(), owner) != types.end()) {
            plan.places[i] = {inFolder(file, lastNeeded(plan, i, owner)) + ".h"};
            continue;
        }
        for (std::size_t j = i + 1; j < plan.items.size() && plan.places[i].empty() && !item.name.empty(); ++j) {
            const bool special = item.kind == ItemKind::Comment || item.kind == ItemKind::Directive;
            if (!special && !item.name.starts_with("operator") && item.isUsedBy(plan.items[j])) {
                plan.places[i] = plan.places[j];
            }
        }
        // A short name that a header gives to all who include it: into every part that uses it, or into the last one.
        if (item.kind == ItemKind::Using && !item.words.count("namespace")) {
            for (std::size_t j = i + 1; j < plan.items.size(); ++j) {
                if (isOwnType(plan.items[j]) && item.isUsedBy(plan.items[j])) {
                    plan.places[i].insert(plan.places[j].begin(), plan.places[j].end());
                }
            }
            if (plan.places[i].empty()) {
                plan.places[i] = {inFolder(file, types.back()) + ".h"};
            }
            continue;
        }
        const bool isTool = isHelper(item) && !item.name.starts_with("operator") && !item.text.starts_with("Q_");
        const bool hasMain = std::find(types.begin(), types.end(), file.stem()) != types.end();
        if (isTool && !hasMain && plan.places[i].empty()) {
            plan.places[i] = {file.path()};
        }
        for (std::size_t j = i; j-- > 0 && plan.places[i].empty();) {
            if (isOwnType(plan.items[j]) && item.words.count(plan.items[j].name)) {
                plan.places[i] = {inFolder(file, plan.items[j].name) + ".h"};
            }
        }
    }
    placeRest(plan);
    emit(plan);
}

// Task<void> TaskPromise<void>::get() {...} stands behind Task, which itself needs TaskPromise: there it stays.
std::string Splitter::lastNeeded(const Plan &plan, std::size_t at, const std::string &owner)
{
    std::string last = owner;
    bool isBehind = false;
    for (std::size_t i = 0; i < at; ++i) {
        const Item &type = plan.items[i];
        if (!isOwnType(type)) {
            continue;
        }
        if (type.name == owner) {
            isBehind = true;
        } else if (isBehind && plan.items[at].words.count(type.name) && type.words.count(owner)) {
            last = type.name;
        }
    }
    return last;
}

// #define CASE(Cls) Suite<Cls>::run() has a home of its own when nothing after it in the header needs it.
bool Splitter::isMacroOver(const Plan &plan, std::size_t at, const std::vector<std::string> &types)
{
    const Item &item = plan.items[at];
    if (item.kind != ItemKind::Directive || item.name != "define") {
        return false;
    }
    const std::set<std::string> words = Words::used(item.text);
    const std::string code = item.text.substr(item.text.find("define") + 6);
    const std::vector<Token> tokens = TokenReader::read(code);
    const std::string name = tokens.empty() ? "" : std::string(tokens[0].text);
    for (std::size_t j = at + 1; j < plan.items.size(); ++j) {
        const bool own = plan.places[j].count(plan.file->path()) > 0;
        if (!own && plan.items[j].kind != ItemKind::Comment && Words::used(plan.items[j].text).count(name)) {
            return false;
        }
    }
    return std::any_of(types.begin(), types.end(), [&](const std::string &type) { return words.count(type) > 0; });
}

void Splitter::splitSource(const SourceFile &file)
{
    Plan plan{&file, file.items(), {}, {}};
    renameLocals(plan);
    plan.places.resize(plan.items.size());
    placeTypes(plan);
    placeMethods(plan);
    placeNested(plan);
    placeHelpers(plan);
    shareHelpers(plan);
    spellOut(plan);
    reportUnused(plan);
    moveBodies(plan);
    placeRest(plan);
    emit(plan);
}

// With no user there is no place for it either.
void Splitter::reportUnused(const Plan &plan)
{
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item &item = plan.items[i];
        const bool isPlain = item.kind == ItemKind::Function && item.owner.empty() && item.isLocal() && !item.isDeclaration;
        const bool isNamed = std::any_of(plan.items.begin(), plan.items.end(), [&](const Item &user) {
            return &user != &item && user.words.count(item.name);
        });
        if (isPlain && !isNamed && plan.places[i].empty() && !item.words.empty() && !item.name.starts_with("operator")) {
            fail(*plan.file, item, "is used by nothing: take it out");
        }
    }
}

void Splitter::renameLocals(Plan &plan)
{
    for (const Item &item : plan.items) {
        if (isOwnType(item)) {
            const std::string name = freeName(*plan.file, item);
            if (name != item.name) {
                plan.names[item.name] = name;
            }
        }
    }
    if (plan.names.empty()) {
        return;
    }
    const auto change = [&](std::string_view word, std::string_view) {
        const auto found = plan.names.find(std::string(word));
        return found == plan.names.end() ? std::string(word) : found->second;
    };
    for (Item &item : plan.items) {
        // In a method the class's own type of that name is meant.
        const bool isMeant = std::any_of(plan.names.begin(), plan.names.end(), [&](const auto &name) {
            return !isOwnType(item) && item.words.count(name.first) && hasMember(item, name.first);
        });
        if (isMeant) {
            continue;
        }
        item.text = Words::replaced(item.text, change);
        item.name = change(item.name, "");
        for (std::string &owner : item.owner) {
            owner = change(owner, "");
        }
        std::set<std::string> words;
        for (const std::string &word : item.words) {
            words.insert(change(word, ""));
        }
        item.words = std::move(words);
        if (isOwnType(item)) {
            m_types.insert(item.name);
            m_members[item.name].merge(Words::members(item.text));
        }
    }
}

std::string Splitter::freeName(const SourceFile &file, const Item &type) const
{
    const auto chosen = m_settings.newNames.find(file.path() + ":" + type.name);
    if (chosen != m_settings.newNames.end()) {
        return chosen->second;
    }
    const auto same = m_files.find(lower(inFolder(file, type.name)));
    bool taken = same != m_files.end() && same->second.size() > 1;
    // A name in two test programs is no problem; one in a library and in anything else is.
    for (const std::string &other : m_qualified.at(qualified(type))) {
        const bool bothTests = other.starts_with("tests/") && file.path().starts_with("tests/");
        taken = taken || (other != file.path() && !bothTests);
    }
    if (!taken || type.isObjC) {
        return type.name;
    }
    const std::string stem = camel(file.stem());
    return stem.ends_with(type.name) ? stem : stem + type.name;
}

bool Splitter::isSuite(const Plan &plan, const std::string &type) const
{
    return type.starts_with("Tst") ||
           std::any_of(plan.items.begin(), plan.items.end(),
                       [&](const Item &item) { return isCase(item) && item.words.count(type); });
}

void Splitter::placeTypes(Plan &plan) const
{
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item &item = plan.items[i];
        if (!isOwnType(item)) {
            continue;
        }
        const bool suite = isSuite(plan, item.name);
        plan.places[i] = {inFolder(*plan.file, item.name) + (suite ? extension(*plan.file) : ".h")};
    }
}

void Splitter::placeMethods(Plan &plan) const
{
    const bool stays = m_settings.keepApart.count(plan.file->path()) > 0;
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item &item = plan.items[i];
        const std::string owner = classOf(item);
        if (!plan.places[i].empty() || isInclude(item)) {
            continue;
        }
        if (!owner.empty()) {
            plan.places[i] = {stays ? plan.file->path() : inFolder(*plan.file, owner) + extension(*plan.file)};
        } else if (isCase(item)) {
            for (const std::string &word : item.words) {
                if (m_types.count(word) && isSuite(plan, word)) {
                    plan.places[i] = {inFolder(*plan.file, word) + extension(*plan.file)};
                }
            }
        } else if (item.kind == ItemKind::TestCase || (isHelper(item) && !item.isLocal() && !item.isDeclaration)) {
            const bool isShown = item.kind != ItemKind::Loose && !plan.file->path().starts_with("tests/");
            if (item.kind == ItemKind::TestCase || item.name == "main" || isShown) {
                plan.places[i] = {plan.file->path()};
            }
        }
    }
}

// Helpers, constants and aliases go where they are used, also by way of another helper.
void Splitter::placeHelpers(Plan &plan) const
{
    std::vector<std::size_t> open;
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        if (isOpen(plan, i)) {
            open.push_back(i);
        }
    }
    placeHelpers(plan, open);
}

bool Splitter::isOpen(const Plan &plan, std::size_t at)
{
    const Item &item = plan.items[at];
    const bool open = isHelper(item) || isAlias(item) || isExternal(item) || item.kind == ItemKind::Forward ||
                      (item.kind == ItemKind::Using && item.words.count("namespace") == 0);
    const bool isFixed = isHelper(item) && plan.places[at].count(plan.file->path()) && !item.isLocal() &&
                         !plan.file->path().starts_with("tests/");
    return open && !isFixed && !item.words.empty() && !item.name.empty() && item.name != "main";
}

// What a helper needs, also by way of another one.
std::vector<std::size_t> Splitter::neededBy(const Plan &plan, const Item &helper) const
{
    std::vector<std::size_t> needed;
    std::vector<const Item *> users = {&helper};
    std::set<std::size_t> done;
    for (std::size_t at = 0; at < users.size(); ++at) {
        for (std::size_t i = 0; i < plan.items.size(); ++i) {
            const Item &item = plan.items[i];
            if (&item != &helper && item.name != helper.name && isOpen(plan, i) && uses(*users[at], item) &&
                done.insert(i).second) {
                needed.push_back(i);
                users.push_back(&item);
            }
        }
    }
    return needed;
}

void Splitter::placeHelpers(Plan &plan, const std::vector<std::size_t> &open) const
{
    for (bool again = true; again;) {
        again = false;
        for (const std::size_t i : open) {
            const Item &item = plan.items[i];
            std::string name = item.name;
            if (name.starts_with("operator")) {
                name.clear();
            }
            const std::size_t before = plan.places[i].size();
            for (std::size_t j = 0; j < plan.items.size(); ++j) {
                const Item &user = plan.items[j];
                const bool sameName = user.name == item.name && user.owner.empty();
                if (item.kind == ItemKind::Using && j < i && (user.shared + user.helpers).empty()) {
                    continue; // it stands behind, so it was not meant
                }
                const bool wanted = name.empty() ? std::any_of(item.words.begin(), item.words.end(),
                                                             [&](const std::string &word) {
                                                                 return isOwnType(user) && user.name == word;
                                                             })
                                               : uses(user, item);
                if (i != j && !sameName && wanted) {
                    plan.places[i].insert(plan.places[j].begin(), plan.places[j].end());
                }
            }
            again = again || plan.places[i].size() != before;
        }
    }
}

void Splitter::shareHelpers(Plan &plan)
{
    // Which one is shared can change where others are used.
    std::vector<std::set<std::string>> before;
    while (before != plan.places) {
        before = plan.places;
        shareOnce(plan);
    }
}

void Splitter::shareOnce(Plan &plan)
{
    // The last one first: it may use the others, and then they follow it.
    for (std::size_t i = plan.items.size(); i-- > 0;) {
        const Item item = plan.items[i]; // a copy: a new type may move the list
        if (isAlias(item)) {
            keepAliasInside(plan, i);
        }
        if (!isHelper(item) || item.name.starts_with("operator") || item.name.empty() || item.kind == ItemKind::Comment) {
            continue;
        }
        const bool toHeader = std::any_of(plan.places[i].begin(), plan.places[i].end(),
                                          [](const std::string &place) { return place.ends_with(".h"); });
        if (item.isDeclaration && item.isLocal()) {
            plan.places[i] = placesOfBody(plan, item.name); // members need no declaration before their use
        } else if (plan.places[i].size() > 1 || toHeader) {
            shareHelper(plan, i);
        }
    }
}

// A type that moves to a header takes the short names it uses along as its own, so that nobody else sees them.
void Splitter::keepAliasInside(Plan &plan, std::size_t at)
{
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        Item &type = plan.items[i];
        const bool canHold = type.kind == ItemKind::Type && !plan.places[i].empty() && !type.isObjC && !type.isEnum;
        if (!canHold || !plan.items[at].isUsedBy(type) || !plan.places[i].begin()->ends_with(".h")) {
            continue;
        }
        plan.places[at].erase(*plan.places[i].begin());
        if (type.name == plan.items[at].name || type.aliases.find(plan.items[at].text) != std::string::npos) {
            continue;
        }
        type.aliases = plan.items[at].text + "\n" + type.aliases;
        type.words.insert(plan.items[at].words.begin(), plan.items[at].words.end());
        plan.places[at].erase(*plan.places[i].begin());
    }
    if (plan.places[at].empty()) {
        plan.items[at].words.clear();
    }
    if (placeNested(plan)) {
        placeHelpers(plan);
    }
}

// A table of a type can't be inside the type, and so nothing can that needs the table.
bool Splitter::canOwn(const Plan &plan, std::size_t at, const Item &type) const
{
    const Item &helper = plan.items[at];
    const auto isTable = [&](const Item &item) {
        return item.kind == ItemKind::Loose && !isAlias(item) && item.words.count(type.name) > 0;
    };
    const std::vector<std::size_t> needed = neededBy(plan, helper);
    const auto members = m_members.find(type.name);
    const bool taken = members != m_members.end() && members->second.count(helper.name) > 0;
    return !taken && !isTable(helper) &&
           std::none_of(needed.begin(), needed.end(), [&](std::size_t i) { return isTable(plan.items[i]); });
}

// Whether the user's own namespace has a type of that name.
bool Splitter::isHidden(const Plan &plan, const Item &name, const Item &user)
{
    return user.namespaces != name.namespaces &&
           std::any_of(plan.items.begin(), plan.items.end(), [&](const Item &item) {
               return isOwnType(item) && item.name == name.name && item.namespaces == user.namespaces;
           });
}

// using base::Json; is not for everybody who includes a header: there the name is written out.
void Splitter::spellOut(Plan &plan) const
{
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item item = plan.items[i];
        if (item.kind != ItemKind::Using || item.words.count("namespace")) {
            continue;
        }
        const std::size_t begin = item.text.rfind("using ") + 6;
        const std::string full = item.text.substr(begin, item.text.rfind(';') - begin);
        const auto change = [&](std::string_view word, std::string_view) {
            return word == item.name ? full : std::string(word);
        };
        const std::set<std::string> places = plan.places[i];
        for (const std::string &place : places) {
            if (!place.ends_with(".h")) {
                continue;
            }
            plan.places[i].erase(place);
            for (std::size_t j = 0; j < plan.items.size(); ++j) {
                Item &user = plan.items[j];
                const bool sees = item.namespaces.size() <= user.namespaces.size() &&
                                  std::equal(item.namespaces.begin(), item.namespaces.end(), user.namespaces.begin());
                const bool isEarlier = j < i && (user.shared + user.helpers).empty();
                const bool isOther = isEarlier || hasMember(user, item.name) || isHidden(plan, item, user);
                if (user.kind == ItemKind::Using || !plan.places[j].count(place) || !sees || isOther) {
                    continue;
                }
                if (plan.places[j].size() > 1) {
                    continue; // an alias in several files; they have the name from elsewhere
                }
                for (std::string *text : {&user.text, &user.aliases, &user.shared, &user.helpers}) {
                    *text = Words::replaced(*text, change);
                }
            }
        }
    }
}

void Splitter::shareHelper(Plan &plan, std::size_t at)
{
    // The first local type that uses it and can see all that it needs itself.
    std::size_t newest = 0;
    for (std::size_t i = 0; i < at; ++i) {
        newest = isOwnType(plan.items[i]) && plan.items[at].words.count(plan.items[i].name) ? i : newest;
    }
    std::string owner;
    std::size_t home = plan.items.size();
    for (std::size_t i = newest; i < plan.items.size() && home == plan.items.size(); ++i) {
        const Item &type = plan.items[i];
        const bool uses = isOwnType(type) && !type.isTemplate && !type.isEnum &&
                          canOwn(plan, at, type) &&
                          plan.places[at].count(*plan.places[i].begin()) && plan.places[i].begin()->ends_with(".h");
        if (uses || (i == newest && newest > 0 && plan.items[at].kind == ItemKind::Function && isOwnType(type) && !type.isEnum && !type.isTemplate &&
                     canOwn(plan, at, type))) {
            home = i;
        }
    }
    Item helper = plan.items[at];
    const auto chosen = m_settings.sharedHelpers.find(plan.file->path());
    if (home == plan.items.size() && chosen != m_settings.sharedHelpers.end()) {
        owner = chosen->second;
        const auto made = std::find_if(plan.items.begin(), plan.items.end(),
                                       [&](const Item &item) { return isOwnType(item) && item.name == owner; });
        home = std::size_t(made - plan.items.begin());
        if (made == plan.items.end()) {
            if (m_files.count(lower(inFolder(*plan.file, owner))) || m_shared.count(owner)) {
                fail(*plan.file, helper, "is to go into " + owner + ", but there is a class of that name");
            }
            m_shared.insert(owner);
            Item type;
            type.kind = ItemKind::Type;
            type.name = owner;
            type.namespaces = helper.namespaces;
            type.conditions = helper.conditions;
            type.begin = helper.begin;
            type.text = "class " + owner + " {\n};";
            type.words = {"class", owner};
            plan.items.push_back(type);
            plan.places.push_back({inFolder(*plan.file, owner) + ".h"});
            m_types.insert(owner);
        }
    }
    if (home >= plan.items.size()) {
        fail(*plan.file, helper, "is used by several classes, and none of them can own it");
        return;
    }
    Item &type = plan.items[home];
    owner = type.name;
    const std::string &place = *plan.places[home].begin();
    const bool everywhere = plan.places[at].size() > 1 || !plan.places[at].count(place);
    std::string text = helper.text;
    if (!helper.isStatic) {
        const std::size_t start = startOfCode(text);
        const bool isValue = helper.kind == ItemKind::Loose;
        const bool isConstant = helper.words.count("constexpr") > 0;
        const bool isEnum = text.compare(start, 4, "enum") == 0;
        text.insert(start, isEnum ? "" : isValue && !isConstant ? "static inline " : "static ");
    }
    if (!helper.conditions.empty() && helper.conditions != type.conditions) {
        for (const std::string &condition : helper.conditions) {
            text = "#if " + condition + "\n" + text + "\n#endif";
        }
    }
    std::string &members = everywhere ? type.shared : type.helpers;
    members = text + "\n" + (text.find('\n') == std::string::npos ? "" : "\n") + members;
    type.words.insert(helper.words.begin(), helper.words.end());
    // Elsewhere it is called by its class.
    const auto change = [&](std::string_view word, std::string_view) {
        const bool other = std::find(helper.also.begin(), helper.also.end(), word) != helper.also.end();
        return (word == helper.name || other ? owner + "::" : std::string()) + std::string(word);
    };
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const bool inside = i == home || plan.places[i] == plan.places[home];
        const bool isSame = plan.items[i].name == helper.name && plan.items[i].owner.empty();
        if (i != at && !inside && !isSame && uses(plan.items[i], helper) && !isInclude(plan.items[i])) {
            Item &user = plan.items[i];
            for (std::string *text : {&user.text, &user.aliases, &user.shared, &user.helpers}) {
                *text = Words::requalified(*text, helper.namespaces, helper.name, owner);
            }
            if (hasMember(plan.items[i], helper.name)) { // without its namespace the member is meant
                plan.items[i].words.insert(owner);
                continue;
            }
            for (std::string *text : {&user.text, &user.aliases, &user.shared, &user.helpers}) {
                const bool isBody = text != &user.text || user.kind == ItemKind::Type;
                *text = Words::replacedUnlessLocal(*text, isBody, change);
            }
            plan.items[i].words.insert(owner);
        }
    }
    plan.places[at].clear();
    plan.items[at].words.clear();
    // What it needs follows it.
    const std::vector<std::size_t> needed = neededBy(plan, helper);
    for (const std::size_t i : needed) {
        plan.places[i].clear();
    }
    placeHelpers(plan, needed);
    if (placeNested(plan)) {
        placeHelpers(plan);
    }
}

// What stands among the includes, such as "#define NOMINMAX", belongs to them.
std::size_t Splitter::endOfPreamble(const std::vector<Item> &items)
{
    std::size_t end = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const bool real = items[i].kind != ItemKind::Directive && items[i].kind != ItemKind::Comment &&
                          items[i].kind != ItemKind::Using;
        if (real) {
            break;
        }
        end = isInclude(items[i]) ? i + 1 : end;
    }
    return end;
}

// Comments and directives stay with their neighbours, and "using namespace" goes everywhere.
void Splitter::placeRest(Plan &plan) const
{
    std::set<std::string> all;
    for (const auto &places : plan.places) {
        all.insert(places.begin(), places.end());
    }
    if (all.empty()) {
        all = {plan.file->path()};
    }
    const std::string own = all.count(plan.file->path()) ? plan.file->path() : "";
    bool isTop = true;
    const std::size_t preamble = endOfPreamble(plan.items);
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item &item = plan.items[i];
        if (i < preamble && item.kind == ItemKind::Directive) {
            continue;
        }
        const bool loose = item.kind == ItemKind::Comment || (item.kind == ItemKind::Directive && !isInclude(item));
        if (item.kind == ItemKind::Using && item.words.count("namespace")) {
            plan.places[i] = all;
            // namespace fs = std::filesystem;
            const bool isShort = item.text.find("using ") == std::string::npos;
            std::erase_if(plan.places[i], [&](const std::string &place) {
                bool used = !isShort;
                for (std::size_t j = 0; j < plan.items.size(); ++j) {
                    used = used || (i != j && plan.places[j].count(place) && plan.items[j].words.count(item.name));
                }
                return !used;
            });
        } else if (loose && isTop && item.kind == ItemKind::Comment && !own.empty()) {
            plan.places[i] = {own};
        } else if (loose) {
            const bool back = item.name == "undef" || item.text.find("pop") != std::string::npos;
            for (std::size_t step = 1; step < plan.items.size() && plan.places[i].empty(); ++step) {
                const std::size_t next = back ? i - step : i + step;
                if (next < plan.items.size() && plan.places[next].size() == 1) {
                    plan.places[i] = plan.places[next];
                }
            }
        }
        isTop = isTop && loose;
        if (plan.places[i].empty() && loose) {
            plan.places[i] = {*all.begin()};
        }
    }
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item &item = plan.items[i];
        const bool gone = i < preamble || item.words.empty() || isInclude(item) || item.kind == ItemKind::Forward ||
                          item.kind == ItemKind::Using || (item.isDeclaration && item.isLocal());
        if (plan.places[i].empty() && !gone) {
            plan.places[i] = {own.empty() ? *all.begin() : own};
        }
    }
}

bool Splitter::isInHeader(const Plan &plan, const std::string &type)
{
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        if (isOwnType(plan.items[i]) && plan.items[i].name == type && !plan.places[i].empty()) {
            return plan.places[i].begin()->ends_with(".h");
        }
    }
    return false;
}

// struct Client::Impl {...}; stays with its class, unless a type that has a header needs all of it.
bool Splitter::placeNested(Plan &plan) const
{
    bool any = false;
    for (bool again = true; again;) {
        again = false;
        for (std::size_t i = 0; i < plan.items.size(); ++i) {
            const Item &item = plan.items[i];
            if (item.kind != ItemKind::Type || item.owner.empty() || plan.places[i].empty() ||
                plan.places[i].begin()->ends_with(".h")) {
                continue;
            }
            for (std::size_t j = 0; j < plan.items.size(); ++j) {
                const Item &user = plan.items[j];
                const bool shown = plan.places[j].size() == 1 && plan.places[j].begin()->ends_with(".h");
                if (shown && user.words.count(item.name) && user.words.count(item.owner.back())) {
                    plan.places[i] = {inFolder(*plan.file, item.owner.back() + item.name) + ".h"};
                    again = any = true;
                    break;
                }
            }
        }
    }
    return any;
}

// A type that gets a header of its own leaves its longer functions in the source file beside it.
void Splitter::moveBodies(Plan &plan) const
{
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        Item &type = plan.items[i];
        const bool isPlain = isOwnType(type) && !type.isTemplate && !type.isEnum && !type.isObjC && type.text.find('{') != std::string::npos;
        if (!isPlain || plan.places[i].size() != 1 || !plan.places[i].begin()->ends_with(".h")) {
            continue;
        }
        if (!(type.aliases + type.shared + type.helpers).empty()) {
            type.text = ClassBody(type.text).with(type.aliases, type.shared, type.helpers);
            type.aliases = type.shared = type.helpers = "";
        }
        const BodyMover mover(type.text, type.name, typesOf(type));
        const std::string text = mover.header(); // a copy: the mover reads the old text
        std::vector<Item> functions;
        for (const std::string &body : mover.bodies()) {
            Item function;
            function.kind = ItemKind::Function;
            function.name = type.name;
            function.owner = {type.name};
            function.namespaces = type.namespaces;
            function.conditions = type.conditions;
            function.begin = type.begin;
            function.line = type.line;
            function.text = body;
            function.words = Words::used(body);
            functions.push_back(function);
        }
        if (functions.empty()) {
            continue;
        }
        type.text = text;
        const std::string source = inFolder(*plan.file, type.name) + extension(*plan.file);
        const std::vector<std::set<std::string>> places(functions.size(), {source});
        plan.items.insert(plan.items.begin() + std::ptrdiff_t(i) + 1, functions.begin(), functions.end());
        plan.places.insert(plan.places.begin() + std::ptrdiff_t(i) + 1, places.begin(), places.end());
        i += functions.size();
    }
}

// The names of types that it has itself or from the classes it comes from
std::set<std::string> Splitter::typesOf(const Item &type) const
{
    std::set<std::string> names;
    const std::vector<Token> tokens = TokenReader::read(type.text);
    std::size_t head = 0;
    for (std::size_t i = 0; i < tokens.size() && !tokens[i].is("{"); ++i) {
        head = i;
    }
    const auto collect = [&](const std::string &text) {
        const std::vector<Token> all = TokenReader::read(text);
        int depth = 0;
        for (std::size_t i = 0; i + 1 < all.size(); ++i) {
            depth += all[i].is("{") ? 1 : all[i].is("}") ? -1 : 0;
            const bool isType = depth == 1 && (all[i].is("struct") || all[i].is("class") || all[i].is("enum") || all[i].is("using"));
            const std::size_t name = isType && (all[i + 1].is("class") || all[i + 1].is("struct")) ? i + 2 : i + 1;
            if (isType && name + 1 < all.size() && all[name].isWord() && !all[name + 1].is("::")) {
                names.emplace(all[name].text);
            }
        }
    };
    collect(type.text);
    for (std::size_t i = 0; i <= head && head > 0; ++i) {
        for (const SourceFile &file : m_project.files()) {
            for (const Item &item : file.items()) {
                if (tokens[i].isWord() && isOwnType(item) && item.name == tokens[i].text && item.name != type.name) {
                    collect(item.text);
                }
            }
        }
    }
    return names;
}

void Splitter::emit(const Plan &plan)
{
    const std::string &path = plan.file->path();
    std::set<std::string> all;
    for (const auto &places : plan.places) {
        all.insert(places.begin(), places.end());
    }
    const bool same = all.empty() || (all.size() == 1 && all.count(path) && plan.names.empty());
    if (!same) {
        for (const std::string &place : all) {
            m_drafts[place].isRebuilt = true;
        }
    }
    if (all.empty()) {
        m_drafts[path].origins = {path};
        m_drafts[path].text = plan.file->text();
    }
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const bool isShown = plan.items[i].kind == ItemKind::Forward && isInHeader(plan, plan.items[i].name);
        for (const std::string &place : isShown ? std::set<std::string>() : plan.places[i]) {
            Item item = plan.items[i];
            if (!(item.aliases + item.shared + item.helpers).empty()) {
                item.text = ClassBody(item.text).with(item.aliases, item.shared, item.helpers);
            }
            const bool isMethod = !item.owner.empty() && isInHeader(plan, classOf(item));
            if ((place != path && place.ends_with(".h")) || isMethod) {
                std::erase(item.namespaces, std::string());
            }
            // Two source files may include it now.
            const bool isPlain = item.kind == ItemKind::Function && !item.isStatic && !item.isTemplate &&
                                 !item.words.count("inline") && !item.words.count("constexpr");
            if (isPlain && place.ends_with(".h")) {
                item.text.insert(startOfCode(item.text), "inline ");
            }
            const Draft &draft = m_drafts[place];
            const bool twice = isOwnType(item) && std::any_of(draft.items.begin(), draft.items.end(), [&](const Item &one) {
                return isOwnType(one) && one.name == item.name && one.conditions == item.conditions &&
                       one.text.find('<') == std::string::npos && !one.isTemplate;
            });
            if (twice) {
                fail(*plan.file, item, "would be twice in " + place + ": it needs another name");
            }
            m_drafts[place].add(path, std::move(item));
        }
    }
    for (const std::string &place : all) {
        Draft &draft = m_drafts[place];
        draft.isRebuilt = draft.isRebuilt || draft.origins.size() > 1;
        draft.text = draft.isRebuilt ? "" : plan.file->text();
    }
}

// Not when its class has a member of that name: then that one is meant.
bool Splitter::uses(const Item &user, const Item &helper) const
{
    if (!helper.isUsedBy(user)) {
        return false;
    }
    if (user.kind == ItemKind::Function && helper.also.empty() && Words::isLocal(user.text, helper.name)) {
        return false;
    }
    if (!hasMember(user, helper.name)) {
        return true;
    }
    const std::string type = isOwnType(user) ? user.name : classOf(user);
    const auto members = m_members.find(type);
    // Headers OAuthDoor::keepDevice() {...}: what stands before the class is not looked up in it.
    if (Words::isQualified(user.text, helper.namespaces, helper.name) ||
        (!isOwnType(user) && Words::isBefore(user.text, helper.name, type))) {
        return true;
    }
    return std::any_of(helper.also.begin(), helper.also.end(), [&](const std::string &name) {
        return user.words.count(name) && !members->second.count(name);
    });
}

// The source files a function is in that is declared before.
std::set<std::string> Splitter::placesOfBody(const Plan &plan, const std::string &function)
{
    std::set<std::string> places;
    for (std::size_t i = 0; i < plan.items.size(); ++i) {
        const Item &item = plan.items[i];
        if (item.kind == ItemKind::Function && item.owner.empty() && item.name == function) {
            places.insert(plan.places[i].begin(), plan.places[i].end());
        }
    }
    std::erase_if(places, [](const std::string &place) { return place.ends_with(".h"); });
    return places;
}

bool Splitter::hasMember(const Item &user, const std::string &name) const
{
    const std::string type = isOwnType(user) ? user.name : classOf(user);
    const auto members = m_members.find(type);
    return !type.empty() && members != m_members.end() && members->second.count(name) > 0;
}

std::string Splitter::classOf(const Item &item) const
{
    for (const std::string &owner : item.owner) {
        if (m_types.count(owner)) {
            return owner;
        }
    }
    return item.owner.empty() ? std::string() : item.owner.front();
}

void Splitter::fail(const SourceFile &file, const Item &item, const std::string &why)
{
    m_problems.push_back(file.path() + ":" + std::to_string(item.line) + ": " + item.name + " " + why);
}

} // namespace conventions
