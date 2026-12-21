#include "updraft/fleet_ui/ScriptHighlighter.h"
#include "updraft/ui_style/Theme.h"

#include <QApplication>
#include <QMap>

namespace updraft::fleet_ui {

using T = ScriptToken;

namespace {

// ---- the languages: edit a table to change what is coloured ---------------------------------------------------------

const char *const kShellKeywords = R"re(\b(?:if|then|else|elif|fi|for|while|until|do|done|case|esac|in|function|select|return|exit|break|continue|local|export|readonly|declare|set|unset|shift|trap|source)\b)re";
const char *const kShellBuiltins = R"re(\b(?:echo|printf|cd|test|read|eval|exec|cat|grep|sed|awk|curl|wget|rm|mv|cp|mkdir|chmod|chown|sudo|systemctl|launchctl|brew|apt|apt-get|dnf|yum|tar|uname|df|ps|kill|ls|touch|find|xargs|date|sleep|which|command|tee|head|tail|sort|uniq|ln|id|hostname|defaults|softwareupdate|pkill)\b)re";

const char *const kPsKeywords = R"re(\b(?:if|elseif|else|foreach|for|while|do|until|switch|function|filter|param|begin|process|end|try|catch|finally|throw|return|exit|break|continue|trap|in|class|using)\b)re";

const char *const kPyKeywords = R"re(\b(?:and|as|assert|async|await|break|class|continue|def|del|elif|else|except|finally|for|from|global|if|import|in|is|lambda|nonlocal|not|or|pass|raise|return|try|while|with|yield|None|True|False)\b)re";
const char *const kPyBuiltins = R"re(\b(?:print|len|range|open|str|int|float|list|dict|set|tuple|bool|isinstance|enumerate|zip|sorted|sum|min|max|any|all|map|filter|input|type)\b)re";

const char *const kNumber = R"re(\b\d+(?:\.\d+)?\b)re";

// The earlier a rule, the sooner it wins a tie at the same position.
const QList<ScriptLanguage::Definition> &definitions()
{
    static const QList<ScriptLanguage::Definition> defs = {
        {"Shell", {"sh", "bash", "zsh"}, false,
         {{R"re((?<![^\s;&|(])#.*$)re", T::Comment},
          {R"re("(?:[^"\\]|\\.)*"?)re", T::String},
          {R"re('[^']*'?)re", T::String},
          {R"re(\$(?:\{[^}]*\}?|[A-Za-z_]\w*|[0-9@*#?$!-]))re", T::Variable},
          {kShellKeywords, T::Keyword},
          {kShellBuiltins, T::Builtin},
          {kNumber, T::Number},
          {R"re(\[\[?|\]\]?|&&|\|\||[|;&<>=!]+)re", T::Operator}},
         "", "", T::Plain},
        {"PowerShell", {"powershell", "pwsh"}, true,
         {{"#(?!>).*$", T::Comment},
          {R"re("(?:[^"`]|`.)*"?)re", T::String},
          {R"re('(?:[^']|'')*'?)re", T::String},
          {R"re(\$(?:\{[^}]*\}?|[A-Za-z_][\w:]*|[?$^_]))re", T::Variable},
          {R"re(\b[A-Za-z]+-[A-Za-z][A-Za-z0-9]*\b)re", T::Builtin},
          {kPsKeywords, T::Keyword},
          {R"re((?<=\s)-(?:eq|ne|gt|lt|ge|le|like|notlike|match|notmatch|contains|notcontains|in|notin|and|or|not|xor|is|isnot|as|replace|split|join)\b)re", T::Operator},
          {R"re((?<=\s)-[A-Za-z]\w*)re", T::Name},
          {kNumber, T::Number},
          {R"re(\|\||&&|[|;&<>=!]+)re", T::Operator}},
         "<#", "#>", T::Comment},
        {"Batch", {"cmd"}, true,
         {{R"re(^\s*(?:rem(?:\s.*)?|::.*)$)re", T::Comment},
          {R"re("[^"]*"?)re", T::String},
          {R"re(%(?:[~\w:=*\-]+%|[0-9*])|![\w]+!)re", T::Variable},
          {R"re(^\s*:[\w.-]+)re", T::Name},
          {R"re(\b(?:if|else|for|in|do|goto|call|exit|setlocal|endlocal|enabledelayedexpansion|not|exist|defined|errorlevel|equ|neq|lss|leq|gtr|geq)\b)re", T::Keyword},
          {R"re(\b(?:echo|set|copy|move|del|dir|mkdir|rmdir|type|cd|cls|pause|start|title|ver|xcopy|robocopy|reg|net|sc|taskkill|tasklist|findstr|find|where|powershell|msiexec|shutdown|ping|ipconfig|wmic|schtasks)\b)re", T::Builtin},
          {kNumber, T::Number},
          {R"re(&&?|\|\|?|>>?|<)re", T::Operator}},
         "", "", T::Plain},
        {"Python", {"python3"}, false,
         {{"#.*$", T::Comment},
          {R"re((?:[rRbBfF]{0,2})"(?:[^"\\]|\\.)*"?)re", T::String},
          {R"re((?:[rRbBfF]{0,2})'(?:[^'\\]|\\.)*'?)re", T::String},
          {R"re(^\s*@[\w.]+)re", T::Name},
          {kPyKeywords, T::Keyword},
          {kPyBuiltins, T::Builtin},
          {kNumber, T::Number},
          {R"re([+\-*/%=<>!&|^~]+)re", T::Operator}},
         R"re(""")re", R"re(""")re", T::String},
    };
    return defs;
}

} // namespace

// ---- the language ---------------------------------------------------------------------------------------------------

ScriptLanguage::ScriptLanguage(const Definition &def) : m_def(def)
{
    const auto options = QRegularExpression::MultilineOption | (def.ignoreCase ? QRegularExpression::CaseInsensitiveOption : QRegularExpression::NoPatternOption);
    for (const Rule &r : def.rules) m_rules.append(QRegularExpression(QString::fromLatin1(r.pattern), options));
}

const QList<ScriptLanguage> &ScriptLanguage::all()
{
    static const QList<ScriptLanguage> languages = [] {
        QList<ScriptLanguage> out;
        for (const Definition &d : definitions()) out.append(ScriptLanguage(d));
        return out;
    }();
    return languages;
}

bool ScriptLanguage::handles(const QString &interpreter) const
{
    for (const char *name : m_def.interpreters) if (interpreter == QLatin1String(name)) return true;
    return false;
}

const ScriptLanguage *ScriptLanguage::forInterpreter(const QString &interpreter)
{
    for (const ScriptLanguage &l : all()) if (l.handles(interpreter)) return &l;
    return nullptr;
}

// The start of the next multi-line form at or after `from`, or of its end when `closed` asks for that.
int ScriptLanguage::nextBlock(const QString &line, int from, bool *closed, int *length) const
{
    const QString mark = QString::fromLatin1(*closed ? m_def.blockClose : m_def.blockOpen);
    const int at = line.indexOf(mark, from, m_def.ignoreCase ? Qt::CaseInsensitive : Qt::CaseSensitive);
    *length = mark.size();
    return at;
}

QList<ScriptSpan> ScriptLanguage::classify(const QString &line, bool *inBlock) const
{
    QList<ScriptSpan> out;
    const bool hasBlock = m_def.blockOpen[0] != '\0';
    int pos = 0;
    if (*inBlock && hasBlock) {
        bool closing = true;
        int len = 0;
        const int end = nextBlock(line, 0, &closing, &len);
        const int stop = end < 0 ? int(line.size()) : end + len;
        if (stop > 0) out.append({0, stop, m_def.blockKind});
        *inBlock = end < 0;
        pos = stop;
    }
    while (pos < line.size()) {
        int best = -1, bestLen = 0, bestRule = -1;
        for (int i = 0; i < m_rules.size(); ++i) {
            const QRegularExpressionMatch m = m_rules[i].match(line, pos);
            if (!m.hasMatch() || m.capturedLength() == 0) continue;
            if (best < 0 || m.capturedStart() < best) { best = int(m.capturedStart()); bestLen = int(m.capturedLength()); bestRule = i; }
        }
        bool opening = false;
        int blockLen = 0;
        const int block = hasBlock ? nextBlock(line, pos, &opening, &blockLen) : -1;
        if (block >= 0 && (best < 0 || block <= best)) {   // a multi-line form starts first
            bool closing = true;
            int closeLen = 0;
            const int end = nextBlock(line, block + blockLen, &closing, &closeLen);
            const int stop = end < 0 ? int(line.size()) : end + closeLen;
            out.append({block, stop - block, m_def.blockKind});
            *inBlock = end < 0;
            pos = stop;
            continue;
        }
        if (best < 0) break;
        out.append({best, bestLen, m_def.rules[bestRule].kind});
        pos = best + bestLen;
    }
    return out;
}

// ---- the highlighter ------------------------------------------------------------------------------------------------

ScriptHighlighter::ScriptHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc) {}

void ScriptHighlighter::setInterpreter(const QString &interpreter)
{
    if (interpreter == m_interpreter) return;
    m_interpreter = interpreter;
    m_language = ScriptLanguage::forInterpreter(interpreter);
    rehighlight();
}

QTextCharFormat ScriptHighlighter::formatFor(ScriptToken kind, const QPalette &palette)
{
    struct C { const char *light, *dark; bool bold, italic; };
    static const QMap<ScriptToken, C> table = {
        {T::Keyword, {"#8b3fc4", "#c792ea", true, false}},  {T::Builtin, {"#1d4ed8", "#82aaff", false, false}},
        {T::Variable, {"#0f766e", "#5eead4", false, false}}, {T::String, {"#15803d", "#86d98f", false, false}},
        {T::Number, {"#b45309", "#f6c177", false, false}},   {T::Comment, {"#6b7280", "#8b93a1", false, true}},
        {T::Operator, {"#c2410c", "#f78c6c", true, false}},  {T::Name, {"#a16207", "#e5c07b", false, true}},
    };
    QTextCharFormat f;
    const auto it = table.constFind(kind);
    if (it == table.constEnd()) return f;
    f.setForeground(QColor(QLatin1String(ui_style::isDark(palette) ? it->dark : it->light)));
    if (it->bold) f.setFontWeight(QFont::DemiBold);
    f.setFontItalic(it->italic);
    return f;
}

// Block state 1 = the previous line ended inside a multi-line form.
void ScriptHighlighter::highlightBlock(const QString &line)
{
    setCurrentBlockState(0);
    if (!m_language) return;
    bool inBlock = previousBlockState() == 1;
    const QPalette palette = QApplication::palette();
    for (const ScriptSpan &s : m_language->classify(line, &inBlock)) setFormat(s.offset, s.length, formatFor(s.kind, palette));
    setCurrentBlockState(inBlock ? 1 : 0);
}

QList<QList<ScriptSpan>> ScriptHighlighter::classify(const QString &interpreter, const QString &text)
{
    QList<QList<ScriptSpan>> out;
    const ScriptLanguage *language = ScriptLanguage::forInterpreter(interpreter);
    bool inBlock = false;
    for (const QString &line : text.split(QLatin1Char('\n'))) out.append(language ? language->classify(line, &inBlock) : QList<ScriptSpan>());
    return out;
}

} // namespace updraft::fleet_ui
