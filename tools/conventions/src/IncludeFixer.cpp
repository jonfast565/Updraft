#include "IncludeFixer.h"

#include "CodeWriter.h"
#include "ItemParser.h"
#include "Splitter.h"
#include "Words.h"

#include "clang/Tooling/Inclusions/StandardLibrary.h"

#include <algorithm>
#include <filesystem>

namespace conventions {

namespace {

bool isInclude(const Item &item)
{
    return item.kind == ItemKind::Directive && (item.name == "include" || item.name == "import");
}

std::string macroName(const Item &item)
{
    const std::size_t begin = item.text.find_first_not_of(" \t", item.text.find("define") + 6);
    return item.text.substr(begin, item.text.find_first_of(" (\t\n", begin) - begin);
}

std::string stemOf(const std::string &path)
{
    return std::filesystem::path(path).stem().string();
}

} // namespace

IncludeFixer::IncludeFixer(const Project &before, const Drafts &drafts)
    : m_before(before), m_drafts(drafts), m_includes(before)
{
    readDrafts();
    readHomes();
    readSpaces();
    for (const SourceFile &file : before.files()) {
        for (const Includes::Line &line : m_includes.of(file.path())) {
            if (line.name.starts_with("<Q") && line.name.find('/') == std::string::npos) {
                m_qt.insert(line.name);
            }
        }
    }
    for (auto &[path, file] : m_files) {
        startWith(path, file);
    }
    for (auto &[path, file] : m_files) {
        addSiblings(path, file);
    }
    for (bool again = true; again;) {
        again = false;
        for (auto &[path, file] : m_files) {
            again = addMissing(path, file) || again;
        }
    }
    for (auto &[path, file] : m_files) {
        addForwards(path, file);
    }
    checkCycles();
}

void IncludeFixer::readDrafts()
{
    for (const auto &[path, draft] : m_drafts) {
        File &file = m_files[path];
        file.draft = &draft;
        for (const std::string &origin : draft.origins) {
            m_parts[origin].push_back(path);
        }
        std::string code;
        std::string always;
        for (const Item &item : draft.items) {
            if (isInclude(item) || item.kind == ItemKind::Comment) {
                continue;
            }
            code += item.text + "\n";
            always += item.conditions.empty() && item.text.find("#if") == std::string::npos ? item.text + "\n" : "";
            file.spaces.insert(item.namespaces.begin(), item.namespaces.end());
            file.hasPlatformCode = file.hasPlatformCode || !item.conditions.empty();
        }
        file.words = Words::used(code);
        file.always = Words::used(always);
        file.standard = Words::standard(code);
        file.callsSystem = Words::callsSystem(code);
        file.hasLiterals = Words::hasLiterals(code);
        file.spaces.insert(file.words.begin(), file.words.end());
        file.hasPlatformCode = file.hasPlatformCode || code.find("#if") != std::string::npos;
    }
}

void IncludeFixer::readHomes()
{
    for (const auto &[path, draft] : m_drafts) {
        if (!path.ends_with(".h")) {
            continue;
        }
        for (const Item &item : draft.items) {
            const std::string from = draft.origins.size() == 1 ? draft.origins[0] : "";
            if (item.kind == ItemKind::Using && item.words.count("namespace") && !item.namespaces.empty()) {
                std::vector<Item> &opens = m_opens[item.namespaces.back()];
                const bool isNew = std::none_of(opens.begin(), opens.end(), [&](const Item &one) { return one.text == item.text; });
                if (isNew) {
                    opens.push_back(item);
                }
            }
            if (item.kind == ItemKind::Using && item.words.count("namespace")) {
                m_opened[from].insert(item.words.begin(), item.words.end());
            }
            const bool macro = item.kind == ItemKind::Directive && item.name == "define";
            const bool isShort = item.kind == ItemKind::Using && !item.words.count("namespace");
            const bool none = item.kind == ItemKind::Forward || (item.kind == ItemKind::Using && !isShort) ||
                              item.kind == ItemKind::Comment || (item.kind == ItemKind::Directive && !macro);
            const bool isPart = !item.owner.empty() && item.kind != ItemKind::Type;
            if (none || isPart || item.name.empty()) {
                continue;
            }
            std::vector<std::string> all = item.also;
            all.push_back(macro ? macroName(item) : item.name);
            for (const std::string &name : all) {
                m_homes[name].push_back({from, path, item.begin, item.namespaces, item.kind == ItemKind::Type, isShort});
                if (!isShort) {
                    m_names[path].insert(name);
                }
            }
            if (item.kind == ItemKind::Type && !m_files[path].order.count(from)) {
                m_files[path].order[from] = item.begin;
            }
        }
        for (const std::string &from : draft.origins) {
            m_pieces[from].push_back(path);
        }
    }
}

void IncludeFixer::readSpaces()
{
    for (const auto &[path, draft] : m_drafts) {
        for (const Item &item : draft.items) {
            std::string name;
            for (const std::string &space : item.namespaces) {
                name += (name.empty() || space.empty() ? "" : "::") + space;
                m_spaces[path].insert(name);
            }
        }
    }
}

// "using namespace updraft::agent;" in a file that sees nothing of it, and so doesn't know the name
bool IncludeFixer::isUnknown(const std::string &path, const Item &item) const
{
    const std::size_t begin = item.text.rfind("using namespace ");
    if (item.kind != ItemKind::Using || begin == std::string::npos) {
        return false;
    }
    const std::string name = item.text.substr(begin + 16, item.text.rfind(';') - begin - 16);
    const auto has = [&](const std::set<std::string> &spaces) {
        return std::any_of(spaces.begin(), spaces.end(), [&](const std::string &space) {
            return space == name || space.ends_with("::" + name);
        });
    };
    const bool isOurs = std::any_of(m_spaces.begin(), m_spaces.end(), [&](const auto &one) { return has(one.second); });
    std::set<std::string> seen = reachedNow(path);
    seen.insert(path);
    return isOurs && std::none_of(seen.begin(), seen.end(), [&](const std::string &file) {
        const auto spaces = m_spaces.find(file);
        return spaces != m_spaces.end() && has(spaces->second);
    });
}

void IncludeFixer::startWith(const std::string &path, File &file)
{
    if (!file.draft->isRebuilt) {
        for (const Includes::Line &line : m_includes.of(path)) {
            if (line.path.empty()) {
                file.wanted.push_back({line.name, "", line.conditions});
            }
        }
        keepProject(path, file, path);
        return;
    }
    // The header with the same name first: it shows that it stands on its own.
    const std::string own = stemOf(path) + ".h";
    for (const auto &[other, unused] : m_files) {
        const bool same = other != path && std::filesystem::path(other).filename() == own && !path.ends_with(".h");
        const bool near = same && (std::filesystem::path(other).parent_path() == std::filesystem::path(path).parent_path() ||
                                   (other.find("/include/") != std::string::npos &&
                                    path.starts_with(other.substr(0, other.find("/include/")) + "/src/")));
        if (near) {
            want(file, {nameFor(path, other), other, {}});
        }
    }
    std::set<std::string> done;
    for (const std::string &origin : file.draft->origins) {
        if (done.insert(origin).second) {
            keepProject(path, file, origin);
        }
    }
    done.clear();
    for (const std::string &origin : file.draft->origins) {
        if (done.insert(origin).second) {
            keepSystem(path, file, origin);
        }
    }
}

void IncludeFixer::keepProject(const std::string &path, File &file, const std::string &origin)
{
    for (const Includes::Line &line : m_includes.of(origin)) {
        if (line.path.empty()) {
            const bool ours = line.name[0] == '"'; // generated, such as Export.h
            if (ours && file.draft->isRebuilt) {
                want(file, {line.name, "", line.conditions});
            }
            continue;
        }
        const std::vector<std::string> &pieces = m_pieces[line.path];
        const std::string prefix = line.name.substr(1, line.name.rfind('/') == std::string::npos ? 0 : line.name.rfind('/'));
        const bool whole = pieces.size() == 1 && pieces[0] == line.path;
        bool any = false;
        for (const std::string &piece : pieces) {
            const bool stays = whole && (!file.draft->isRebuilt || path == origin);
            if (piece == path || !(stays || names(file, piece))) {
                continue;
            }
            any = true;
            const std::string name = std::filesystem::path(piece).filename().string();
            const bool sameFolder = std::filesystem::path(piece).parent_path() == std::filesystem::path(line.path).parent_path();
            want(file, {sameFolder && path == origin ? "\"" + prefix + name + "\"" : nameFor(path, piece), piece, line.conditions});
        }
        // b.window()->show(): a header can be there for an answer whose type is never named.
        const std::vector<std::string> &parts = m_parts.at(origin);
        const bool isHidden = !path.ends_with(".h") && std::none_of(parts.begin(), parts.end(), [&](const std::string &part) {
            return std::any_of(pieces.begin(), pieces.end(),
                               [&](const std::string &piece) { return names(m_files.at(part), piece); });
        });
        if (!any && (!file.draft->isRebuilt || isHidden)) {
            // Nothing is named: a value of one of the types may be used without its name.
            for (const std::string &piece : pieces) {
                want(file, {nameFor(path, piece), piece, line.conditions});
            }
        }
    }
}

void IncludeFixer::keepSystem(const std::string &path, File &file, const std::string &origin)
{
    const SourceFile *before = m_before.find(origin);
    const std::vector<Item> &items = before->items();
    const std::size_t end = Splitter::endOfPreamble(items);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Item &item = items[i];
        if (item.kind != ItemKind::Directive) {
            continue;
        }
        const bool platform = item.conditions.empty() || file.hasPlatformCode || file.callsSystem || !path.ends_with(".h");
        if (!isInclude(item)) {
            const bool guard = item.name == "pragma" && item.text.find("once") != std::string::npos;
            if (i < end && platform && !guard) {
                want(file, {item.text, "", item.conditions});
            }
            continue;
        }
        const std::size_t open = item.text.find('<', item.text.rfind("#i"));
        if (open == std::string::npos || !platform) {
            continue;
        }
        const std::string name = item.text.substr(open, item.text.find('>', open) + 1 - open);
        // "#define X_IMPLEMENTATION" asks for the header behind it to be read again.
        const bool isAsked = i > 0 && i < end && items[i - 1].name == "define" && !path.ends_with(".h");
        // A Qt class that none of the files names came by way of another one's answer: b.textList()->format()
        const bool isJson = name.starts_with("<QJson") && std::any_of(file.words.begin(), file.words.end(), [](const auto &word) {
            return word.starts_with("QJson");
        });
        const bool isHidden = isJson || (name[1] == 'Q' && (!isNamed(origin, name) || lacksQt(file, origin)));
        if (isAsked || isHidden || !item.conditions.empty() || !isDroppable(name) || usesHeader(file, name)) {
            want(file, {name, "", item.conditions});
        }
    }
}

// Whether it names a class of Qt that came by way of another one's header: QImage with <QPainter>
bool IncludeFixer::lacksQt(const File &file, const std::string &origin) const
{
    static const std::set<std::string> everywhere = {"QString", "QStringList", "QList", "QByteArray", "QObject", "QStringView",
                                                     "QLatin1String", "QChar", "QPoint", "QPointF", "QSize", "QSizeF", "QRect",
                                                     "QRectF", "QVariant", "QMap", "QHash", "QMetaObject"};
    std::set<std::string> included;
    for (const Item &item : m_before.find(origin)->items()) {
        const std::size_t open = item.text.find('<');
        if (isInclude(item) && open != std::string::npos) {
            included.insert(item.text.substr(open + 1, item.text.find('>', open) - open - 1));
        }
    }
    return std::any_of(file.words.begin(), file.words.end(), [&](const std::string &word) {
        const bool isQt = word.size() > 2 && word[0] == 'Q' && std::isupper(static_cast<unsigned char>(word[1])) &&
                          std::islower(static_cast<unsigned char>(word[2]));
        return isQt && !everywhere.count(word) && !included.count(word) && !m_homes.count(word);
    });
}

bool IncludeFixer::isNamed(const std::string &origin, const std::string &header) const
{
    const std::vector<std::string> &pieces = m_parts.at(origin);
    return std::any_of(pieces.begin(), pieces.end(),
                       [&](const std::string &piece) { return usesHeader(m_files.at(piece), header); });
}

// What was in the same file before.
void IncludeFixer::addSiblings(const std::string &path, File &file)
{
    if (!file.draft->isRebuilt) {
        return;
    }
    for (const std::string &word : file.words) {
        const auto found = m_homes.find(word);
        if (found == m_homes.end()) {
            continue;
        }
        for (const Home &home : found->second) {
            const auto &origins = file.draft->origins;
            const bool sibling = !home.isShort && std::find(origins.begin(), origins.end(), home.from) != origins.end();
            if (sibling && home.to != path && isBefore(file, home)) {
                want(file, {nameFor(path, home.to), home.to, {}});
            }
        }
    }
}

bool IncludeFixer::addMissing(const std::string &path, File &file)
{
    const std::set<std::string> before = reachedBefore(file);
    std::set<std::string> now = reachedNow(path);
    const std::size_t count = file.wanted.size();
    for (const std::string &header : before) { // "using namespace" in a header is for all who include it
        const auto opened = m_opened.find(header);
        if (opened != m_opened.end()) {
            file.spaces.insert(opened->second.begin(), opened->second.end());
        }
    }
    for (const std::string &word : file.words) {
        const auto found = m_homes.find(word);
        if (found == m_homes.end()) {
            continue;
        }
        for (const Home &home : found->second) {
            const bool isThere = home.isShort && std::any_of(found->second.begin(), found->second.end(), [&](const Home &one) {
                return one.isShort && one.from == home.from && (now.count(one.to) || one.to == path);
            });
            const bool lost = before.count(home.from) && !now.count(home.to) && home.to != path && !isThere;
            if (!lost || !fits(file, home) || !isBefore(file, home) || reachedNow(home.to).count(path)) {
                continue;
            }
            want(file, {nameFor(path, home.to), home.to, {}});
            now = reachedNow(path);
        }
    }
    for (const std::string &header : before) {
        if ((header[0] == '<' || header[0] == '"') && !now.count(header) && usesHeader(file, header)) {
            want(file, {header, "", {}});
        }
    }
    static const std::set<std::string> without = {"<cstdint>", "<climits>", "<cfloat>", "<cassert>", "<cerrno>", "<version>"};
    const bool hasNone = std::none_of(now.begin(), now.end(), [](const std::string &one) {
        return one[0] == '<' && !without.count(one);
    });
    if (hasNone && (file.standard.count("size_t") || file.standard.count("ptrdiff_t"))) {
        want(file, {"<cstddef>", "", {}});
    }
    // result.value("signers").toArray() never says the name of what it gives.
    static const std::map<std::string, std::string> answers = {{"toArray", "<QJsonArray>"}, {"toObject", "<QJsonObject>"}};
    const bool hasJson = std::any_of(file.words.begin(), file.words.end(),
                                     [](const std::string &word) { return word.starts_with("QJson"); });
    for (const auto &[call, header] : answers) {
        if (file.draft->isRebuilt && hasJson && file.words.count(call) && !now.count(header)) {
            want(file, {header, "", {}});
        }
    }
    for (const std::string &word : file.always) { // <QString> came by way of others
        const std::string header = "<" + word + ">";
        if (file.draft->isRebuilt && m_qt.count(header) && !m_homes.count(word) && !now.count(header)) {
            want(file, {header, "", {}});
        }
    }
    const std::string qml = "<QtQml/qqmlregistration.h>";
    if (file.words.count("QML_ELEMENT") && file.draft->isRebuilt) {
        want(file, {qml, "", {}});
    }
    return file.wanted.size() != count;
}

void IncludeFixer::addForwards(const std::string &path, File &file)
{
    if (!file.draft->isRebuilt) {
        return;
    }
    const std::set<std::string> now = reachedNow(path);
    std::set<std::string> done;
    for (const std::string &origin : file.draft->origins) {
        for (const Item &item : m_before.find(origin)->items()) {
            if (item.kind != ItemKind::Forward || !item.owner.empty() || !file.words.count(item.name)) {
                continue;
            }
            Item shown = item;
            std::erase(shown.namespaces, std::string());
            const auto homes = m_homes.find(item.name);
            bool isShown = false;
            bool there = false;
            for (const Home &home : homes == m_homes.end() ? std::vector<Home>() : homes->second) {
                const bool same = home.namespaces == shown.namespaces;
                isShown = isShown || same;
                there = there || (same && (now.count(home.to) || home.to == path));
            }
            if (!there && done.insert(item.name).second) {
                file.forwards.push_back(isShown ? shown : item);
            }
        }
    }
}

void IncludeFixer::want(File &file, const Wanted &wanted)
{
    for (const Wanted &one : file.wanted) {
        const bool same = one.path.empty() ? one == wanted : one.path == wanted.path;
        if (same || (one.path.empty() && one.name == wanted.name && one.conditions.empty())) {
            return;
        }
    }
    file.wanted.push_back(wanted);
}

void IncludeFixer::checkCycles()
{
    std::set<std::string> told;
    for (const auto &[path, file] : m_files) {
        if (!path.ends_with(".h") || told.count(path)) {
            continue;
        }
        // The shortest way back to where it began.
        std::map<std::string, std::string> cameFrom;
        std::vector<std::string> open = {path};
        for (std::size_t i = 0; i < open.size() && !cameFrom.count(path); ++i) {
            for (const Wanted &wanted : m_files.at(open[i]).wanted) {
                if (!wanted.path.empty() && cameFrom.emplace(wanted.path, open[i]).second) {
                    open.push_back(wanted.path);
                }
            }
        }
        if (!cameFrom.count(path)) {
            continue;
        }
        std::string way = path;
        for (std::string at = cameFrom[path]; at != path; at = cameFrom[at]) {
            way = at + " -> " + way;
            told.insert(at);
        }
        m_problems.push_back("circle: " + path + " -> " + way);
    }
}

bool IncludeFixer::names(const File &file, const std::string &piece) const
{
    const auto found = m_names.find(piece);
    return found != m_names.end() && std::any_of(found->second.begin(), found->second.end(), [&](const std::string &name) {
        return file.words.count(name) > 0;
    });
}

// Whether a name without its namespace can mean this one.
bool IncludeFixer::fits(const File &file, const Home &home) const
{
    return std::all_of(home.namespaces.begin(), home.namespaces.end(), [&](const std::string &space) {
        return space.empty() || space == "updraft" || space.starts_with("extern") || file.spaces.count(space);
    });
}

bool IncludeFixer::usesHeader(const File &file, const std::string &header) const
{
    static const std::map<std::string, std::string> spaces = {
        {"chrono", "<chrono>"}, {"filesystem", "<filesystem>"}, {"ranges", "<ranges>"}, {"numbers", "<numbers>"}, {"this_thread", "<thread>"}};
    if (header.ends_with("/Export.h\"")) { // "updraft/db/Export.h" has UPDRAFT_DB_EXPORT
        std::string macro = header.substr(1, header.size() - 4);
        std::transform(macro.begin(), macro.end(), macro.begin(), [](unsigned char c) {
            return c == '/' ? '_' : char(std::toupper(c));
        });
        return file.words.count(macro) > 0;
    }
    if (header == "<doctest/doctest.h>") {
        return std::any_of(file.words.begin(), file.words.end(), [](const std::string &word) {
            return word.starts_with("REQUIRE") || word.starts_with("CHECK") || word.starts_with("DOCTEST_") ||
                   word == "INFO" || word == "MESSAGE" || word == "CAPTURE" || word == "FAIL" || word == "SUBCASE";
        });
    }
    if (header == "<chrono>" && file.words.count("chrono_literals")) {
        return true;
    }
    if (header.size() > 3 && header[1] == 'Q') {
        return file.words.count(stemOf(header.substr(1, header.size() - 2))) > 0;
    }
    return std::any_of(file.standard.begin(), file.standard.end(), [&](const std::string &name) {
        const auto space = spaces.find(name);
        if (space != spaces.end()) {
            return space->second == header;
        }
        const auto symbol = clang::tooling::stdlib::Symbol::named("std::", name);
        if (!symbol) {
            return false;
        }
        const auto all = symbol->headers();
        // An error code or a size is no reason for a header that others bring along.
        return std::any_of(all.begin(), all.end(), [&](const auto &one) { return one.name() == header; });
    });
}

bool IncludeFixer::isBefore(const File &file, const Home &home) const
{
    const auto mine = file.order.find(home.from);
    return mine == file.order.end() || home.order < mine->second;
}

std::set<std::string> IncludeFixer::reachedBefore(const File &file) const
{
    std::set<std::string> all;
    for (const std::string &origin : file.draft->origins) {
        const std::set<std::string> &reached = m_includes.reached(origin);
        all.insert(reached.begin(), reached.end());
        all.insert(origin);
    }
    return all;
}

std::set<std::string> IncludeFixer::reachedNow(const std::string &path) const
{
    std::set<std::string> all;
    std::vector<const File *> open = {&m_files.at(path)};
    while (!open.empty()) {
        const File *next = open.back();
        open.pop_back();
        for (const Wanted &wanted : next->wanted) {
            if (all.insert(wanted.path.empty() ? wanted.name : wanted.path).second && !wanted.path.empty()) {
                open.push_back(&m_files.at(wanted.path));
            }
        }
    }
    return all;
}

std::string IncludeFixer::nameFor(const std::string &from, const std::string &path)
{
    const std::size_t open = path.find("/include/updraft/");
    if (open != std::string::npos) {
        return "\"" + path.substr(open + 9) + "\"";
    }
    const std::filesystem::path target(path);
    const std::filesystem::path folder = std::filesystem::path(from).parent_path();
    if (target.parent_path() == "tests/support" && folder != target.parent_path()) {
        return "\"support/" + target.filename().string() + "\"";
    }
    return "\"" + target.lexically_relative(folder).generic_string() + "\"";
}

bool IncludeFixer::isDroppable(const std::string &header)
{
    if (header.size() > 3 && header[1] == 'Q' && std::isupper(static_cast<unsigned char>(header[2]))) {
        return header.find('/') == std::string::npos;
    }
    static const std::set<std::string> macros = {"<cassert>", "<cerrno>", "<cctype>", "<climits>", "<cfloat>", "<csignal>",
                                                 "<cstdarg>", "<cstdio>", "<cstdlib>", "<cstring>", "<ctime>", "<cmath>",
                                                 "<cwchar>", "<version>", "<cinttypes>", "<csetjmp>", "<new>", "<ios>", "<bit>"};
    const auto all = clang::tooling::stdlib::Header::all();
    return !macros.count(header) &&
           std::any_of(all.begin(), all.end(), [&](const auto &one) { return one.name() == header; });
}

Project::Texts IncludeFixer::texts() const
{
    Project::Texts texts;
    for (const auto &[path, file] : m_files) {
        texts[path] = file.draft->isRebuilt ? rebuilt(path, file) : edited(path, file);
    }
    return texts;
}

void IncludeFixer::write(std::string &out, const std::vector<Wanted> &wanted)
{
    CodeWriter writer;
    for (const Wanted &one : wanted) {
        Item item;
        item.kind = ItemKind::Directive;
        const bool isLine = one.name[0] != '<' && one.name[0] != '"';
        item.text = isLine ? one.name : "#include " + one.name;
        item.conditions = one.conditions;
        writer.add(item);
    }
    out += writer.text();
}

// agent for "using namespace updraft::agent;"
std::string IncludeFixer::spaceOf(const Item &item)
{
    const std::string name = item.text.substr(0, item.text.rfind(';'));
    return name.substr(name.find_last_of(": ") + 1);
}

// "using namespace updraft::agent;" where nothing of it is named, or "std::chrono_literals" without a 5s.
bool IncludeFixer::isIdle(const Item &item, const File &file) const
{
    // Who includes a header may count on it.
    const bool isShared = std::any_of(file.draft->origins.begin(), file.draft->origins.end(),
                                      [](const std::string &origin) { return origin.ends_with(".h"); });
    if (isShared || item.kind != ItemKind::Using || !item.words.count("namespace") || item.text.find("using ") == std::string::npos) {
        return false;
    }
    const std::string space = spaceOf(item);
    if (space.ends_with("literals")) {
        return !file.hasLiterals;
    }
    bool isOurs = false;
    for (const auto &[word, homes] : m_homes) {
        for (const Home &home : homes) {
            const bool inside = std::find(home.namespaces.begin(), home.namespaces.end(), space) != home.namespaces.end();
            isOurs = isOurs || inside;
            if (inside && file.words.count(word)) {
                return false;
            }
        }
    }
    return isOurs;
}

std::string IncludeFixer::rebuilt(const std::string &path, const File &file) const
{
    std::string out;
    std::size_t first = 0;
    const std::vector<Item> &items = file.draft->items;
    for (; first < items.size() && items[first].kind == ItemKind::Comment && items[first].namespaces.empty() &&
           items[first].conditions.empty() && !path.ends_with(".h");
         ++first) {
        out += items[first].text + "\n";
    }
    if (path.ends_with(".h")) {
        out += "#pragma once\n";
    }
    std::vector<Wanted> project;
    std::vector<Wanted> system;
    std::vector<Wanted> own;
    for (const Wanted &wanted : file.wanted) {
        const bool isOwn = !path.ends_with(".h") && stemOf(wanted.path) == stemOf(path) && own.empty();
        (isOwn ? own : wanted.name[0] == '"' ? project : system).push_back(wanted);
    }
    std::sort(project.begin(), project.end(), [](const Wanted &a, const Wanted &b) {
        return std::pair(a.conditions, a.name) < std::pair(b.conditions, b.name);
    });
    for (const auto *part : {&own, &project, &system}) {
        write(out, *part);
        out += part->empty() ? "" : "\n";
    }
    CodeWriter writer;
    for (const Item &item : file.forwards) {
        writer.add(item);
    }
    for (std::size_t i = first; i < items.size(); ++i) {
        const bool isTwice = items[i].kind == ItemKind::Using &&
                             std::any_of(items.begin(), items.begin() + std::ptrdiff_t(i), [&](const Item &one) {
                                 return one.kind == ItemKind::Using && one.text == items[i].text &&
                                        one.namespaces == items[i].namespaces;
                             });
        if (isTwice) {
            continue;
        }
        if (!isIdle(items[i], file) && !isUnknown(path, items[i])) {
            writer.add(items[i]);
            continue;
        }
        // It may be there for the namespaces that this one opens in turn.
        const auto opens = m_opens.find(spaceOf(items[i]));
        for (Item inner : opens == m_opens.end() ? std::vector<Item>() : opens->second) {
            inner.namespaces = items[i].namespaces;
            const bool isShort = inner.text.find("using ") == std::string::npos; // namespace fs = std::filesystem;
            const bool isThere = std::any_of(items.begin(), items.end(), [&](const Item &one) {
                return one.kind == ItemKind::Using && one.text == inner.text && one.namespaces == inner.namespaces;
            });
            if (!isThere && (isShort ? file.words.count(inner.name) > 0 : !isIdle(inner, file) && !isUnknown(path, inner))) {
                writer.add(inner);
            }
        }
    }
    return out + writer.text();
}

std::string IncludeFixer::edited(const std::string &path, const File &file) const
{
    // Include lines keep their place; new ones go behind the last that names a file of the project.
    std::string text = file.draft->text;
    std::vector<Wanted> open;
    for (const Wanted &wanted : file.wanted) {
        open.push_back(wanted);
    }
    const auto take = [&](const std::string &target) {
        const auto found = std::find_if(open.begin(), open.end(), [&](const Wanted &one) { return one.path == target; });
        std::string name = found == open.end() ? "" : found->name;
        if (found != open.end()) {
            open.erase(found);
        }
        return name;
    };
    struct Edit {
        std::size_t begin, end;
        std::string text;
    };
    std::vector<Edit> edits;
    std::size_t last = std::string::npos;
    const Project::Texts one = {{path, text}};
    std::vector<Includes::Line> lines;
    for (const Item &item : ItemParser(text).read()) {
        if (isInclude(item)) {
            lines.push_back({});
            lines.back().begin = item.begin + item.text.rfind("#i");
            lines.back().text = text.substr(lines.back().begin, text.find('\n', lines.back().begin) - lines.back().begin);
            lines.back().conditions = item.conditions;
        }
    }
    for (const Includes::Line &line : lines) {
        const std::size_t begin = line.text.find_first_of("<\"");
        const std::string name = line.text.substr(begin, line.text.find_first_of(">\"", begin + 1) + 1 - begin);
        std::string target;
        for (const Includes::Line &old : m_includes.of(path)) {
            target = old.name == name ? old.path : target;
        }
        const std::size_t end = line.begin + line.text.size() + 1;
        if (line.conditions.empty()) {
            last = end;
        }
        if (target.empty()) {
            std::erase_if(open, [&](const Wanted &wanted) { return wanted.name == name && wanted.path.empty(); });
            continue;
        }
        const auto pieces = m_pieces.find(target);
        if (pieces != m_pieces.end() && pieces->second.size() == 1 && pieces->second[0] == target) {
            take(target);
            continue;
        }
        std::string now;
        for (const std::string &piece : pieces == m_pieces.end() ? std::vector<std::string>() : pieces->second) {
            const std::string as = take(piece);
            now += as.empty() ? "" : "#include " + as + "\n";
        }
        edits.push_back({line.begin, end, now});
    }
    std::string more;
    write(more, open);
    if (!more.empty()) {
        if (last == std::string::npos) {
            const std::size_t once = text.find("#pragma once");
            last = once == std::string::npos ? 0 : text.find('\n', once) + 1;
        }
        edits.push_back({last, last, more});
    }
    std::stable_sort(edits.begin(), edits.end(), [](const Edit &a, const Edit &b) { return a.begin < b.begin; });
    for (auto edit = edits.rbegin(); edit != edits.rend(); ++edit) {
        text.replace(edit->begin, std::min(edit->end, text.size()) - edit->begin, edit->text);
    }
    return text;
}

} // namespace conventions
