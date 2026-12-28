#include "updraft/uds/FormSource.h"

#include "ScriptText.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Lexer.h"
#include "updraft/uds/ScriptWords.h"
#include "updraft/uds/Token.h"

#include <algorithm>

namespace updraft::uds
{

namespace
{

using T = ScriptText;
using base::Text;
using Tokens = std::vector<Lexer::Token16>;
using View = std::u16string_view;

} // namespace

std::string FormSource::utf8(View s)
{
    return Text::fromUtf16(s);
}

bool FormSource::nameChar(char16_t c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_';
}

bool FormSource::validName(const std::string& s)
{
    const auto matches = [](char c)
    {
        return T::asciiLetter(c) || T::asciiDigit(c) || c == '_';
    };

    return !s.empty() && !T::asciiDigit(s[0]) && std::all_of(s.begin(), s.end(), matches);
}

// `text` between the quotes that need the fewest escapes. A text no quotes can hold comes out wrong, which written()
// notices.
std::string FormSource::quoted(const std::string& text)
{
    const auto holds = [&text](char quote)
    {
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            if (text[i] == '$' && i + 2 < text.size() && text[i + 1] == '\\')
            {
                i += 2;
                continue;
            }

            if (text[i] == quote)
            {
                return true;
            }
        }

        return false;
    };

    for (const char q : { '"', '\'', '`' })
    {
        if (!holds(q))
        {
            return q + text + q;
        }
    }

    return '"' + Text::replaceAll(text, "\"", "$\\\"") + '"';
}

// The places in `code` that name the variable: $NAME and $(NAME), not $$NAME or an escape.
std::vector<std::size_t> FormSource::references(View code, const std::string& variable)
{
    std::vector<std::size_t> out;

    for (std::size_t i = 0; i + 1 < code.size(); ++i)
    {
        if (code[i] != u'$')
        {
            continue;
        }

        if (code[i + 1] == u'$')
        {
            ++i;
            continue;
        }

        if (code[i + 1] == u'\\')
        {
            i += 2;
            continue;
        }

        const std::size_t from = i + (code[i + 1] == u'(' ? 2 : 1);
        std::size_t to = from;

        while (to < code.size() && nameChar(code[to]))
        {
            ++to;
        }

        if (T::ieq(utf8(code.substr(from, to - from)), variable))
        {
            out.push_back(from);
        }

        i = to > from ? to - 1 : i;
    }

    return out;
}

struct FormSource::Line
{
    std::u16string raw;
    Tokens tokens;        // of its code
    std::size_t code = 0; // how much of `raw` is code: a comment may follow
    std::string command;  // lower case, without an OS suffix
    bool whole = true;    // one logical line, with no block comment in it
    bool inMacro = false;
    int conditions = 0; // the !if it is inside of

    void parse(View text)
    {
        std::string open;

        tokens = Lexer::tokenize16(text, &open);
        whole = open.empty() && raw.starts_with(text);
        code = whole ? text.size() : 0;

        while (code > 0 && Lexer::isSpace(raw[code - 1]))
        {
            --code;
        }

        command = T::lower(word(0)).substr(0, word(0).find('.'));
    }

    static Line of(const std::string& text)
    {
        Line line;
        line.raw = Text::toUtf16(text);
        bool comment = false;

        line.parse(Lexer::stripComments16(line.raw, &comment));
        return line;
    }

    std::string word(std::size_t i) const { return i < tokens.size() ? utf8(tokens[i].text) : std::string(); }

    View codeText() const { return View(raw).substr(0, code); }

    std::string indent() const
    {
        return tokens.empty() ? std::string() : utf8(View(raw).substr(0, std::size_t(tokens[0].col) - 1));
    }

    std::string tail() const { return utf8(View(raw).substr(code)); }

    // Where the variable is named, bare (Var, Field, Activation) or after a '$'.
    std::vector<std::size_t> uses(const std::string& variable) const
    {
        if (!whole)
        {
            return references(raw, variable);
        }

        std::vector<std::size_t> at = references(codeText(), variable);

        const auto bare = [&](std::size_t i)
        {
            if (i < tokens.size() && !tokens[i].startsQuoted && T::ieq(word(i), variable))
            {
                at.push_back(std::size_t(tokens[i].col) - 1);
            }
        };

        if (command == "field")
        {
            bare(2);
        }

        for (std::size_t i = 1; i < tokens.size(); ++i)
        {
            const std::string before = T::lower(word(i - 1));

            if (command == "var" || (command == "field" && before == "/if") ||
                (command == "activation" && before == "/key"))
            {
                bare(i);
            }

            if (command == "activation" && before == "/out")
            {
                listed(i, variable, &at);
            }
        }

        std::sort(at.begin(), at.end());
        at.erase(std::unique(at.begin(), at.end()), at.end());
        return at;
    }

private:
    // /out "A|B"
    void listed(std::size_t token, const std::string& variable, std::vector<std::size_t>* at) const
    {
        const std::size_t from = std::size_t(tokens[token].col) - 1;
        for (std::size_t i = from; i < code; ++i)
        {
            std::size_t to = i;

            while (to < code && nameChar(raw[to]))
            {
                ++to;
            }

            if (to > i && T::ieq(utf8(View(raw).substr(i, to - i)), variable))
            {
                at->push_back(i);
            }

            i = std::max(i, to);

            if (i < code && Lexer::isSpace(raw[i]))
            {
                return;
            }
        }
    }
};

// Lines as they are going to be; the ones nobody touched are not in it.
class FormSource::Draft
{
public:
    explicit Draft(const std::vector<Line>& lines)
        : m_lines(lines)
    {}

    std::vector<std::string>& at(int line)
    {
        const auto [it, fresh] = m_changed.try_emplace(line);

        if (fresh)
        {
            it->second = { utf8(m_lines[std::size_t(line) - 1].raw) };
        }

        return it->second;
    }

    bool changed(int line) const { return m_changed.contains(line); }

    std::vector<std::string> now(int line) const
    {
        const auto it = m_changed.find(line);

        return it == m_changed.end() ? std::vector<std::string>{ utf8(m_lines[std::size_t(line) - 1].raw) }
                                     : it->second;
    }

    void remove(int line) { at(line).clear(); }

    void insertBefore(int line, const std::string& text)
    {
        auto& one = at(line);

        one.insert(one.begin(), text);
    }

    void insertAfter(int line, const std::string& text) { at(line).push_back(text); }

    Change done() const
    {
        Change change;

        for (const auto& [line, lines] : m_changed)
        {
            change.edits.push_back({ line, lines });
        }

        return change;
    }

private:
    const std::vector<Line>& m_lines;
    std::map<int, std::vector<std::string>> m_changed;
};

FormSource::FormSource(std::string_view script)
{
    const std::u16string all = Text::toUtf16(script);
    for (std::size_t at = 0; at <= all.size();)
    {
        const std::size_t end = std::min(all.find(u'\n', at), all.size());

        m_lines.emplace_back().raw = all.substr(at, end - at);
        at = end + 1;
    }

    read();
}

FormSource::~FormSource() = default;

void FormSource::read()
{
    bool comment = false;
    bool continued = false;
    bool macro = false;
    int conditions = 0;
    for (Line& l : m_lines)
    {
        const bool inside = comment;
        const std::u16string code = Lexer::stripComments16(l.raw, &comment);
        const bool goesOn = Lexer::endsWithContinuation16(code);

        l.parse(code);
        l.whole = l.whole && !inside && !comment && !continued && !goesOn;

        if (!l.whole)
        {
            l.code = 0;
        }

        if (continued)
        {
            l.command.clear();
        }

        if (l.command == "!macro")
        {
            macro = true;
        }

        if (l.command == "!endif")
        {
            conditions = std::max(0, conditions - 1);
        }

        l.inMacro = macro;
        l.conditions = conditions;

        if (l.command == "!if" || l.command == "!ifdef" || l.command == "!ifndef")
        {
            ++conditions;
        }

        if (l.command == "!macroend")
        {
            macro = false;
        }

        continued = goesOn;
    }

    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        if (const Line& line = m_lines[std::size_t(i) - 1]; line.command == "page" && T::ieq(line.word(1), "custom"))
        {
            readPage(i);
        }
        else if (line.command == "requires")
        {
            readRequirement(i);
        }
    }
}

void FormSource::readPage(int line)
{
    const Line& head = m_lines[std::size_t(line) - 1];
    Page page;
    page.first = page.last = line;
    page.id = head.word(2);
    page.title = head.tokens.size() > 3 && (head.tokens[3].startsQuoted || !T::ieq(head.word(3), "/validate"))
                     ? head.word(3)
                     : page.id;
    page.editable = head.whole && !head.inMacro;

    for (int i = line + 1; i <= int(m_lines.size()) && page.last == line; ++i)
    {
        const Line& otherLine = m_lines[std::size_t(i) - 1];

        if (otherLine.command == "pageend")
        {
            page.last = i;
        }

        if (otherLine.command == "field")
        {
            readField(i, &page);
        }

        if (otherLine.command == "page" || otherLine.command == "section" || otherLine.command == "function")
        {
            break;
        }
    }

    if (page.last == line)
    {
        page.editable = false;
    }

    if (!page.editable)
    {
        for (Field& f : page.fields)
        {
            f.editable = false;
        }
    }

    m_pages.push_back(std::move(page));
}

void FormSource::readField(int line, Page* page) const
{
    const Line& otherLine = m_lines[std::size_t(line) - 1];
    Field field;
    field.line = line;
    field.editable = otherLine.whole;
    std::vector<std::string> words;

    for (std::size_t i = 1; i < otherLine.tokens.size(); ++i)
    {
        const std::string word = otherLine.word(i);
        const std::string flag = T::lower(word);
        const bool value = i + 1 < otherLine.tokens.size();
        if (otherLine.tokens[i].startsQuoted || !word.starts_with('/'))
        {
            words.push_back(word);
        }
        else if (flag == "/required")
        {
            field.ir.required = true;
        }
        else if (flag == "/if" && value)
        {
            field.ir.showIf = T::upper(otherLine.word(++i));
        }
        else if (flag == "/pattern" && value)
        {
            field.ir.pattern = otherLine.word(++i);
        }
        else if (flag == "/options" && value)
        {
            field.ir.options = T::splitNonEmpty(otherLine.word(++i), '|');
        }
        else
        {
            field.editable = false;
        }
    }

    if (words.size() < 3 || words.size() > 4)
    {
        field.editable = false;
    }

    words.resize(4);
    field.ir.kind = T::lower(words[0]);
    field.ir.var = T::upper(words[1]);
    field.ir.label = words[2];
    field.ir.def = words[3];

    if (!T::has(ScriptWords::fieldKinds(), field.ir.kind) || !validName(field.ir.var))
    {
        field.editable = false;
    }

    page->fields.push_back(std::move(field));
}

void FormSource::readRequirement(int line)
{
    const Line& otherLine = m_lines[std::size_t(line) - 1];
    Requirement requirement;
    requirement.line = line;
    requirement.kind = T::lower(otherLine.word(1));
    requirement.always = otherLine.conditions == 0;
    requirement.editable =
        otherLine.whole && !otherLine.inMacro && T::has(ScriptWords::firstArgument("requires"), requirement.kind);

    const auto known = ScriptWords::flags("requires");
    for (std::size_t i = 2; i < otherLine.tokens.size(); ++i)
    {
        const std::string word = otherLine.word(i);

        if (Text::contains(word, "${"))
        {
            requirement.editable = false;
        }

        if (otherLine.tokens[i].startsQuoted || !word.starts_with('/'))
        {
            requirement.values.push_back(word);
            continue;
        }

        if (!T::has(known, T::lower(word)) || i + 1 >= otherLine.tokens.size())
        {
            requirement.editable = false;
        }

        requirement.flags.emplace_back(word, otherLine.word(++i));
    }

    if (requirement.values.empty())
    {
        requirement.editable = false;
    }

    m_requirements.push_back(std::move(requirement));
}

std::string FormSource::header(const char* command) const
{
    for (const Line& l : m_lines)
    {
        if (l.command == command && !l.inMacro && l.tokens.size() > 1)
        {
            return l.word(1);
        }
    }

    return {};
}

std::string FormSource::programName() const
{
    const std::string name = header("name");

    return shown(name.empty() ? header("product") : name);
}

std::string FormSource::shown(const std::string& text) const
{
    std::string out = text;

    for (int depth = 0; depth < 4 && Text::contains(out, "$"); ++depth)
    {
        // one define may be made of another
        const std::string before = out;

        out = filledIn(out);

        if (out == before || out.size() > 4096)
        {
            return before;
        }
    }

    return out;
}

std::string FormSource::filledIn(std::string text) const
{
    for (const auto& [variable, command] : { std::pair{ "$NAME", "name" }, std::pair{ "$VERSION", "version" } })
    {
        if (Text::contains(text, variable))
        {
            text = Text::replaceAll(text, variable, header(command));
        }
    }

    for (const Line& line : m_lines)
    {
        if (line.command == "!define" && line.tokens.size() > 2)
        {
            text = Text::replaceAll(text, "${" + line.word(1) + "}", line.word(2));
        }
    }

    return text;
}

bool FormSource::declared(const std::string& variable) const
{
    const auto matches = [&](const Line& l)
    {
        if (l.command != "var" && l.command != "langstring")
        {
            return false;
        }

        for (std::size_t i = 1; i < l.tokens.size(); ++i)
        {
            if (T::ieq(l.word(i), variable))
            {
                return true;
            }
        }

        return false;
    };

    return std::any_of(m_lines.begin(), m_lines.end(), matches);
}

std::string FormSource::freeVariable(const std::string& kind) const
{
    static const std::map<std::string, std::string> stems =
    {
        {
            "text",
            "TEXT"
        },
        {
            "check",
            "CHECK"
        },
        {
            "dir",
            "FOLDER"
        },
        {
            "combo",
            "LIST"
        },
        {
            "radio",
            "CHOICE"
        }
    };

    const auto it = stems.find(kind);
    for (int n = 1;; ++n)
    {
        if (const std::string name = (it == stems.end() ? "FIELD" : it->second) + std::to_string(n); !declared(name))
        {
            return name;
        }
    }
}

std::string FormSource::freePageId() const
{
    for (int n = 1;; ++n)
    {
        const std::string id = n == 1 ? "options" : "options" + std::to_string(n);

        const auto matches = [&](const Page& p)
        {
            return T::ieq(p.id, id);
        };

        if (std::none_of(m_pages.begin(), m_pages.end(), matches))
        {
            return id;
        }
    }
}

const FormSource::Page* FormSource::pageAt(int page) const
{
    return page >= 0 && page < int(m_pages.size()) ? &m_pages[std::size_t(page)] : nullptr;
}

const FormSource::Field* FormSource::fieldAt(int page, int field) const
{
    const Page* otherPage = pageAt(page);

    return otherPage && field >= 0 && field < int(otherPage->fields.size()) ? &otherPage->fields[std::size_t(field)]
                                                                            : nullptr;
}

namespace
{

const char* const kByHand = "Change this one in the script.";

} // namespace

FormSource::Change FormSource::refused(std::string why)
{
    FormSource::Change change;
    change.error = std::move(why);

    return change;
}

// A field as a line of script, without its indent.
std::string FormSource::fieldText(const std::string& command, const FieldIR& f)
{
    std::string text = command + " " + f.kind + " " + f.var + " " + quoted(f.label);

    if (!f.def.empty())
    {
        text += " " + quoted(f.def);
    }

    if (!f.options.empty())
    {
        text += " /options " + quoted(Text::join(f.options, "|"));
    }

    if (!f.pattern.empty())
    {
        text += " /pattern " + quoted(f.pattern);
    }

    if (f.required)
    {
        text += " /required";
    }

    if (!f.showIf.empty())
    {
        text += " /if " + f.showIf;
    }

    return text;
}

// Whether a line reads back as the words it was made of: some texts, like one that ends in "$\", can't be written.
bool FormSource::readsBack(const std::string& line, const std::vector<std::string>& words)
{
    std::string open;
    const auto tokens = Lexer::tokenize(line, &open);
    std::size_t found = 0;

    for (const Token& t : tokens)
    {
        if (found < words.size() && t.text == words[found])
        {
            ++found;
        }
    }

    return open.empty() && line.find('\n') == std::string::npos && found == words.size();
}

std::vector<std::string> FormSource::wordsOf(const FieldIR& f)
{
    std::vector<std::string> list = { f.kind, f.var, f.label };

    if (!f.def.empty())
    {
        list.push_back(f.def);
    }

    if (!f.options.empty())
    {
        list.push_back(Text::join(f.options, "|"));
    }

    if (!f.pattern.empty())
    {
        list.push_back(f.pattern);
    }

    return list;
}

std::string FormSource::checkField(const FieldIR& f) const
{
    if (!validName(f.var))
    {
        return "A variable is letters, digits and _, and doesn't start with a digit.";
    }

    if (isBuiltinVariable(T::upper(f.var)))
    {
        return "$" + f.var + " is one of Updraft's own variables.";
    }

    const bool choice = f.kind == "combo" || f.kind == "radio";
    if (choice && f.options.size() < 2)
    {
        return "It needs at least two choices.";
    }

    if (!readsBack(fieldText("Field", f), wordsOf(f)))
    {
        return "That text can't be written in a script.";
    }

    return {};
}

// After the last variable that is always declared, else before the first page or section.
void FormSource::declare(const std::string& variable, Draft* d) const
{
    int after = 0;
    int before = 0;

    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        const Line& line = m_lines[std::size_t(i) - 1];

        if (line.inMacro || line.conditions || !line.whole)
        {
            continue;
        }

        if (line.command == "var")
        {
            after = i;
        }

        if (!before && (line.command == "page" || line.command == "section" || line.command == "function"))
        {
            before = i;
        }
    }

    const std::string text = "Var " + variable;
    if (after)
    {
        d->insertAfter(after, m_lines[std::size_t(after) - 1].indent() + text);
    }
    else if (before)
    {
        d->insertBefore(before, "");
        d->insertBefore(before, text);
    }
    else
    {
        d->insertAfter(int(m_lines.size()), text);
    }
}

void FormSource::undeclare(const std::string& variable, Draft* d) const
{
    std::vector<int> declarations;

    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        if (!declarationsAt(i, variable, *d, &declarations))
        {
            return;
        }
    }

    for (const int i : declarations)
    {
        const Line line = Line::of(d->now(i).front());
        const std::string rest = otherVariables(line, variable);
        const bool others = !rest.empty() && !T::ieq(rest, " /GLOBAL");
        if (others)
        {
            d->at(i) = { line.indent() + line.word(0) + rest + line.tail() };
        }
        else
        {
            d->remove(i);
        }
    }
}

bool FormSource::declarationsAt(int number, const std::string& variable, const Draft& d,
                                std::vector<int>* declarations) const
{
    const Line& line = m_lines[std::size_t(number) - 1];

    if (!line.whole && Text::contains(T::upper(utf8(line.raw)), variable))
    {
        return false; // can't tell
    }

    for (const std::string& text : d.now(number))
    {
        const Line now = d.changed(number) ? Line::of(text) : line;

        if (now.uses(variable).empty())
        {
            continue;
        }

        if (now.command != "var")
        {
            return false;
        }

        declarations->push_back(number);
    }

    return true;
}

std::string FormSource::otherVariables(const Line& declaration, const std::string& variable)
{
    std::string others;

    for (std::size_t i = 1; i < declaration.tokens.size(); ++i)
    {
        if (!T::ieq(declaration.word(i), variable))
        {
            others += " " + declaration.word(i);
        }
    }

    return others;
}

void FormSource::rename(const std::string& from, const std::string& to, Draft* d) const
{
    const std::u16string name = Text::toUtf16(to);
    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        const Line& line = m_lines[std::size_t(i) - 1];
        const auto places = line.uses(from);

        if (places.empty())
        {
            continue;
        }

        std::u16string text = line.raw;

        for (auto at = places.rbegin(); at != places.rend(); ++at)
        {
            text.replace(*at, from.size(), name);
        }

        d->at(i) = { utf8(text) };
    }
}

FormSource::Change FormSource::addPage(const std::string& title) const
{
    const std::string id = freePageId();
    const std::string variable = freeVariable("text");
    FieldIR f;
    f.kind = "text";
    f.var = variable;
    f.label = "New text";
    const std::string head = "Page custom \"" + id + "\" " + quoted(title);

    if (!readsBack(head, { id, title }))
    {
        return refused("That title can't be written in a script.");
    }

    std::vector<std::string> block = { head, "  " + fieldText("Field", f), "PageEnd" };

    int install = 0;
    int lastPage = 0;
    int firstBlock = 0;

    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        const Line& line = m_lines[std::size_t(i) - 1];

        if (line.inMacro || !line.whole)
        {
            continue;
        }

        if (line.command == "page" && T::ieq(line.word(1), "instfiles") && !install)
        {
            install = i;
        }

        if (line.command == "page" || line.command == "pageend")
        {
            lastPage = i;
        }

        if (!firstBlock && (line.command == "section" || line.command == "function"))
        {
            firstBlock = i;
        }
    }

    if (!lastPage)
    {
        // the pages a script without any gets, which naming one would take away
        block.insert(block.begin(), { "Page welcome", "Page directory", "Page components" });
        block.insert(block.end(), { "Page instfiles", "Page finish", "" });
    }

    Draft draft(m_lines);

    declare(variable, &draft);

    if (install || (!lastPage && firstBlock))
    {
        auto& at = draft.at(install ? install : firstBlock);

        at.insert(at.end() - 1, block.begin(), block.end());
    }
    else
    {
        for (const std::string& l : block)
        {
            draft.insertAfter(lastPage ? lastPage : int(m_lines.size()), l);
        }
    }

    return draft.done();
}

FormSource::Change FormSource::retitle(int page, const std::string& title) const
{
    const Page* otherPage = pageAt(page);

    if (!otherPage || !otherPage->editable)
    {
        return refused(kByHand);
    }

    const Line& line = m_lines[std::size_t(otherPage->first) - 1];
    std::string rest;

    const bool titled = line.tokens.size() > 3 && (line.tokens[3].startsQuoted || !T::ieq(line.word(3), "/validate"));
    for (std::size_t i = titled ? 4 : 3; i < line.tokens.size(); ++i)
    {
        rest += " " + (line.tokens[i].startsQuoted ? quoted(line.word(i)) : line.word(i));
    }

    const std::string text =
        line.word(0) + " " + line.word(1) + " " + quoted(otherPage->id) + " " + quoted(title) + rest;

    if (title.empty())
    {
        return refused("A page needs a title.");
    }

    if (!readsBack(text, { otherPage->id, title }))
    {
        return refused("That title can't be written in a script.");
    }

    Draft draft(m_lines);
    draft.at(otherPage->first) = { line.indent() + text + line.tail() };

    return draft.done();
}

FormSource::Change FormSource::removePage(int page) const
{
    const Page* otherPage = pageAt(page);

    if (!otherPage || !otherPage->editable)
    {
        return refused(kByHand);
    }

    Draft draft(m_lines);

    for (int i = otherPage->first; i <= otherPage->last; ++i)
    {
        draft.remove(i);
    }

    for (const Field& f : otherPage->fields)
    {
        undeclare(f.ir.var, &draft);
    }

    return draft.done();
}

FormSource::Change FormSource::addField(int page, const std::string& kind) const
{
    static const std::map<std::string, std::string> labels =
    {
        {
            "text",
            "New text"
        },
        {
            "check",
            "New checkbox"
        },
        {
            "dir",
            "New folder"
        },
        {
            "combo",
            "New dropdown"
        },
        {
            "radio",
            "New choice"
        }
    };

    const Page* otherPage = pageAt(page);
    const auto label = labels.find(kind);

    if (!otherPage || !otherPage->editable || label == labels.end())
    {
        return refused(kByHand);
    }

    FieldIR f;
    f.kind = kind;
    f.var = freeVariable(kind);
    f.label = label->second;

    if (kind == "combo" || kind == "radio")
    {
        f.options = { "First", "Second" };
    }

    if (kind == "check")
    {
        f.def = "0";
    }

    if (kind == "dir")
    {
        f.def = "$INSTDIR/data";
    }

    const Line& above =
        m_lines[std::size_t(otherPage->fields.empty() ? otherPage->first : otherPage->fields.back().line) - 1];
    Draft draft(m_lines);

    declare(f.var, &draft);
    draft.insertBefore(otherPage->last,
                       above.indent() + (otherPage->fields.empty() ? "  " : "") + fieldText("Field", f));
    return draft.done();
}

FormSource::Change FormSource::change(int page, int field, const FieldIR& to) const
{
    const Field* otherField = fieldAt(page, field);

    if (!otherField || !otherField->editable)
    {
        return refused(kByHand);
    }

    FieldIR next = to;
    next.var = T::upper(next.var);

    if (const std::string why = checkField(next); !why.empty())
    {
        return refused(why);
    }

    const bool renamed = next.var != otherField->ir.var;

    if (renamed && declared(next.var))
    {
        return refused("There is a variable " + next.var + " already.");
    }

    Draft draft(m_lines);

    if (renamed)
    {
        rename(otherField->ir.var, next.var, &draft);
    }

    const Line& line = m_lines[std::size_t(otherField->line) - 1];

    draft.at(otherField->line) = { line.indent() + fieldText(line.word(0), next) + line.tail() };
    return draft.done();
}

FormSource::Change FormSource::move(int page, int field, int by) const
{
    const Field* otherField = fieldAt(page, field);
    const Field* nextField = fieldAt(page, field + by);

    if (!otherField || !nextField)
    {
        return refused("It is at the end already.");
    }

    if (!otherField->editable || !nextField->editable)
    {
        return refused(kByHand);
    }

    const Field *upper = by < 0 ? nextField : otherField, *lower = by < 0 ? otherField : nextField;

    if (lower->ir.showIf == upper->ir.var)
    {
        return refused("\"" + lower->ir.label + "\" has to stay below the checkbox it depends on.");
    }

    for (int i = upper->line; i <= lower->line; ++i)
    {
        if (m_lines[std::size_t(i) - 1].command.starts_with('!'))
        {
            return refused(kByHand); // in or out of an !if
        }
    }

    Draft draft(m_lines);
    draft.at(otherField->line) = { utf8(m_lines[std::size_t(nextField->line) - 1].raw) };
    draft.at(nextField->line) = { utf8(m_lines[std::size_t(otherField->line) - 1].raw) };

    return draft.done();
}

FormSource::Change FormSource::removeField(int page, int field) const
{
    const Page* otherPage = pageAt(page);
    const Field* otherField = fieldAt(page, field);

    if (!otherField || !otherField->editable)
    {
        return refused(kByHand);
    }

    if (otherPage->fields.size() == 1)
    {
        return refused("A page needs a field. Remove the page instead.");
    }

    Draft draft(m_lines);

    draft.remove(otherField->line);

    for (const Field& other : otherPage->fields)
    {
        if (other.ir.showIf != otherField->ir.var)
        {
            continue;
        }

        if (!other.editable)
        {
            return refused("\"" + other.ir.label + "\" depends on it.");
        }

        FieldIR free = other.ir;

        free.showIf.clear();

        const Line& line = m_lines[std::size_t(other.line) - 1];

        draft.at(other.line) = { line.indent() + fieldText(line.word(0), free) + line.tail() };
    }

    undeclare(otherField->ir.var, &draft);
    return draft.done();
}

std::string FormSource::requirementText(const std::string& command, const FormSource::Requirement& r)
{
    const auto plain = [](const std::string& s)
    {
        const auto matches = [](char c)
        {
            return T::asciiLetter(c) || T::asciiDigit(c) || c == '.' || c == '-' || c == '_';
        };

        return !s.empty() && std::all_of(s.begin(), s.end(), matches);
    };

    std::string text = command + " " + r.kind;

    for (const std::string& v : r.values)
    {
        text += " " + (plain(v) ? v : quoted(v));
    }

    for (const auto& [flag, value] : r.flags)
    {
        text += " " + flag + " " + quoted(value);
    }

    return text;
}

// What the compiler has against the line, by itself; "" when nothing.
std::string FormSource::checkRequirement(const FormSource::Requirement& r)
{
    if (r.kind == "check")
    {
        return {}; // its function is in the script
    }

    const std::string text = requirementText("Requires", r);
    std::vector<std::string> words = { r.kind };

    words.insert(words.end(), r.values.begin(), r.values.end());

    if (!readsBack(text, words))
    {
        return "That text can't be written in a script.";
    }

    const std::string script =
        text + "\nProduct \"a\"\nName \"A\"\nVersion 1.0.0\nInstallDir \"$TEMP/a\"\nSection \"s\"\nSectionEnd\n";
    const auto compiled = compileSource("requirement", script, {});
    for (const Diagnostic& d : compiled.diagnostics)
    {
        if (d.severity == Diagnostic::Severity::Error && d.line == 1)
        {
            return d.message;
        }
    }

    return {};
}

// After the last one that always counts, else after the lines that say what the program is.
FormSource::Change FormSource::addRequirement(const Requirement& r) const
{
    if (const std::string why = checkRequirement(r); !why.empty())
    {
        return refused(why);
    }

    static const std::vector<std::string> head =
    {
        "product", "name", "version", "installdir", "requestexecutionlevel", "wizardicon", "wizardimage", "wizardcolor",
        "macbundleid"
    };

    int after = 0;
    int last = 0;

    for (int i = 1; i <= int(m_lines.size()); ++i)
    {
        const Line& line = m_lines[std::size_t(i) - 1];

        if (line.inMacro || line.conditions || !line.whole)
        {
            continue;
        }

        if (T::has(head, line.command))
        {
            after = i;
        }

        if (line.command == "requires")
        {
            last = i;
        }
    }

    Draft draft(m_lines);

    const std::string text = requirementText("Requires", r);
    if (last || after)
    {
        draft.insertAfter(last ? last : after, text);
    }
    else
    {
        draft.insertBefore(1, text);
    }

    return draft.done();
}

FormSource::Change FormSource::changeRequirement(int index, const Requirement& to) const
{
    if (index < 0 || index >= int(m_requirements.size()) || !m_requirements[std::size_t(index)].editable)
    {
        return refused(kByHand);
    }

    if (const std::string why = checkRequirement(to); !why.empty())
    {
        return refused(why);
    }

    const int line = m_requirements[std::size_t(index)].line;
    const Line& otherLine = m_lines[std::size_t(line) - 1];
    Draft draft(m_lines);
    draft.at(line) = { otherLine.indent() + requirementText(otherLine.word(0), to) + otherLine.tail() };

    return draft.done();
}

FormSource::Change FormSource::removeRequirement(int index) const
{
    if (index < 0 || index >= int(m_requirements.size()) || !m_requirements[std::size_t(index)].editable)
    {
        return refused(kByHand);
    }

    Draft draft(m_lines);

    draft.remove(m_requirements[std::size_t(index)].line);
    return draft.done();
}

std::string FormSource::apply(std::string_view script, const std::vector<Edit>& edits)
{
    std::vector<std::string> lines = Text::split(script, '\n');

    for (auto e = edits.rbegin(); e != edits.rend(); ++e)
    {
        const auto at = lines.erase(lines.begin() + (e->line - 1));

        lines.insert(at, e->lines.begin(), e->lines.end());
    }

    return Text::join(lines, "\n");
}

} // namespace updraft::uds
