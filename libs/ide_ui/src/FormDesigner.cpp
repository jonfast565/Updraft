#include "updraft/ide_ui/FormDesigner.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QSignalBlocker>

namespace updraft::ide_ui {

using ui_style::InfoBubble;
using uds::FieldIR;
using uds::FormSource;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }

// In front of a row of controls; as wide in each, so that they line up.
QLabel *caption(const QString &text)
{
    auto *l = new QLabel(text);
    l->setFixedWidth(l->fontMetrics().horizontalAdvance(QStringLiteral("Add field")) + 10);
    return l;
}

QToolButton *tool(const QString &name, ui_style::Glyph glyph)
{
    auto *b = new QToolButton;
    b->setObjectName(QStringLiteral("flat"));
    b->setIcon(ui_style::icon(glyph));
    b->setAccessibleName(name);
    b->setToolTip(name);
    return b;
}
}

FormDesigner::FormDesigner(QWidget *parent)
    : QWidget(parent), m_stack(new QStackedWidget), m_pages(new QComboBox), m_addPage(new QPushButton(QStringLiteral("Add page"))),
      m_addFirst(new QPushButton(QStringLiteral("Add page"))), m_removePage(tool(QStringLiteral("Remove page"), ui_style::Glyph::Cancel)),
      m_up(new QToolButton), m_down(new QToolButton), m_remove(tool(QStringLiteral("Remove field"), ui_style::Glyph::Cancel)), m_title(new QLineEdit),
      m_canvas(new FormCanvas), m_wizard(new WizardFrame(m_title, m_canvas)), m_fieldBar(nullptr), m_properties(nullptr), m_about(new QLabel), m_form(new QFormLayout), m_label(new QLineEdit), m_variable(new QLineEdit),
      m_default(new QLineEdit), m_pattern(new QLineEdit), m_on(new QCheckBox(QStringLiteral("Ticked at first"))), m_required(new QCheckBox(QStringLiteral("Required"))),
      m_choice(new QComboBox), m_showIf(new QComboBox), m_choices(new QPlainTextEdit), m_message(new QLabel)
{
    auto *none = new QWidget;
    auto *n = new QVBoxLayout(none);
    auto *what = new QLabel(QStringLiteral("No custom pages yet"));
    what->setAlignment(Qt::AlignCenter);
    m_addFirst->setObjectName(QStringLiteral("primary"));
    n->addStretch(1);
    n->addWidget(what);
    auto *first = new QWidget;
    first->setLayout(InfoBubble::beside(m_addFirst, QStringLiteral("custom pages"),
                                        QStringLiteral("A custom page asks the person installing for something: a name, a folder, which options they want. "
                                                       "The answers are variables your script can use.")));
    n->addWidget(first, 0, Qt::AlignHCenter);
    n->addStretch(2);

    auto *work = new QWidget;
    auto *l = new QVBoxLayout(work);
    l->setContentsMargins(0, 8, 0, 0);
    l->setSpacing(8);
    l->addWidget(buildPageBar());
    l->addWidget(m_fieldBar = buildFieldBar());
    l->addWidget(m_wizard, 1);
    l->addWidget(m_properties = buildProperties());
    m_stack->addWidget(none);
    m_stack->addWidget(work);
    m_message->setAccessibleName(QStringLiteral("Why the change was not made"));
    m_message->setObjectName(QStringLiteral("callout"));
    m_message->setMargin(6);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setWordWrap(true);
    m_message->hide();
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    all->addWidget(m_stack, 1);
    all->addWidget(m_message);

    for (QPushButton *b : {m_addPage, m_addFirst})
        connect(b, &QPushButton::clicked, this, [this] {
            const int next = int(m_source->pages().size());
            const auto c = m_source->addPage("Options");
            int at = 0;   // where it will be: after the pages in front of it
            if (c.ok()) for (const auto &p : m_source->pages()) at += p.first < c.edits.back().line;
            m_page = c.ok() ? qMin(at, next) : m_page;
            m_field = 0;
            ask(c);
        });
    connect(m_canvas, &FormCanvas::pickedChanged, this, [this](int f) { m_field = f; fillProperties(); if (field()) emit lineWanted(field()->line); });
    connect(m_canvas, &FormCanvas::removeRequested, m_remove, &QToolButton::click);
    setScript({});
}

QWidget *FormDesigner::buildPageBar()
{
    m_pages->setAccessibleName(QStringLiteral("Page"));
    m_title->setAccessibleName(QStringLiteral("Title of the page"));
    m_title->setPlaceholderText(QStringLiteral("Title"));
    m_title->setToolTip(QStringLiteral("Click to change the title"));
    auto *w = new QWidget;
    auto *row = new QHBoxLayout(w);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    row->addWidget(caption(QStringLiteral("Page")));
    row->addWidget(m_pages, 1);
    row->addWidget(m_addPage);
    row->addWidget(m_removePage);
    connect(m_pages, &QComboBox::activated, this, [this](int i) { m_page = i; m_field = 0; fill(); if (page()) emit lineWanted(page()->first); });
    connect(m_removePage, &QToolButton::clicked, this, [this] { const int at = m_page; m_field = 0; if (ask(m_source->removePage(at))) m_field = 0; });
    connect(m_title, &QLineEdit::editingFinished, this, [this] {
        if (m_filling || !page() || m_title->text() == q(page()->title)) return;
        if (!ask(m_source->retitle(m_page, m_title->text().toStdString()))) m_title->setText(q(page()->title));
    });
    return w;
}

QWidget *FormDesigner::buildFieldBar()
{
    static const struct { const char *kind, *text; } kinds[] = {{"text", "Text"}, {"check", "Checkbox"}, {"dir", "Folder"}, {"combo", "Dropdown"}, {"radio", "Choice"}};
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(4);
    l->addWidget(caption(QStringLiteral("Add field")));
    for (const auto &k : kinds) {
        auto *b = new QPushButton(QLatin1String(k.text));
        b->setObjectName(QStringLiteral("add-") + QLatin1String(k.kind));
        b->setAccessibleName(QStringLiteral("Add %1").arg(QLatin1String(k.text).toString().toLower()));
        const std::string kind = k.kind;
        connect(b, &QPushButton::clicked, this, [this, kind] {
            if (!page()) return;
            const int before = m_field;
            m_field = int(page()->fields.size());
            if (!ask(m_source->addField(m_page, kind))) m_field = before;
            else { m_label->setFocus(); m_label->selectAll(); }
        });
        l->addWidget(b);
    }
    l->addStretch(1);
    return w;
}

// What can be done to the picked field as a whole, beside its name.
QHBoxLayout *FormDesigner::buildFieldHead()
{
    auto *l = new QHBoxLayout;
    l->setSpacing(4);
    QFont bold = m_about->font();
    bold.setBold(true);
    m_about->setFont(bold);
    m_about->setTextFormat(Qt::PlainText);
    l->addWidget(m_about, 1);
    for (const auto &[b, by, name, arrow] : {std::tuple{m_up, -1, "Move up", u'↑'}, {m_down, 1, "Move down", u'↓'}}) {
        b->setObjectName(QStringLiteral("flat"));
        b->setText(QString(arrow));
        b->setAccessibleName(QLatin1String(name));
        b->setToolTip(QLatin1String(name));
        connect(b, &QToolButton::clicked, this, [this, by = by] {
            const auto c = m_source->move(m_page, m_field, by);
            if (c.ok()) m_field += by;
            ask(c);
        });
        l->addWidget(b);
    }
    connect(m_remove, &QToolButton::clicked, this, [this] {
        const auto c = m_source->removeField(m_page, m_field);
        if (c.ok()) m_field = qMin(m_field, int(page()->fields.size()) - 2);
        ask(c);
    });
    l->addWidget(m_remove);
    return l;
}

QWidget *FormDesigner::buildProperties()
{
    auto *w = new QFrame;
    w->setObjectName(QStringLiteral("card"));
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(12, 8, 12, 10);
    l->addLayout(buildFieldHead());
    l->addLayout(m_form);
    m_form->setContentsMargins(0, 0, 0, 0);
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_label->setAccessibleName(QStringLiteral("Label"));
    m_variable->setAccessibleName(QStringLiteral("Variable"));
    m_default->setAccessibleName(QStringLiteral("Default"));
    m_choice->setAccessibleName(QStringLiteral("Default choice"));
    m_choices->setAccessibleName(QStringLiteral("Choices, one per line"));
    m_choices->setObjectName(QStringLiteral("field"));
    m_choices->setTabChangesFocus(true);
    m_choices->setFixedHeight(66);
    m_choices->installEventFilter(this);
    m_pattern->setAccessibleName(QStringLiteral("Pattern"));
    m_pattern->setPlaceholderText(QStringLiteral("Any text"));
    m_showIf->setAccessibleName(QStringLiteral("Show only if"));
    m_form->addRow(QStringLiteral("Label"), m_label);
    const auto explained = [this](const QString &label, QWidget *field, const QString &about, const QString &text) {
        auto *holder = new QWidget;
        auto *line = InfoBubble::beside(field, about, text, true);
        line->setContentsMargins(0, 0, 0, 0);
        holder->setLayout(line);
        m_form->addRow(label, holder);
    };
    explained(QStringLiteral("Variable"), m_variable, QStringLiteral("variables"),
              QStringLiteral("The name your script uses for the answer: a field with the variable COLOR is $COLOR in the script. A checkbox is 1 or 0. "
                             "Renaming it here renames it in the whole script."));
    m_form->addRow(QStringLiteral("Choices"), m_choices);
    m_form->addRow(QStringLiteral("Default"), m_default);
    m_form->addRow(QStringLiteral("Default"), m_choice);
    m_form->addRow(QString(), m_on);
    m_form->addRow(QString(), m_required);
    explained(QStringLiteral("Pattern"), m_pattern, QStringLiteral("patterns"),
              QStringLiteral("A regular expression the whole answer has to match, for example [A-Z0-9-]{10,} for a licence key. Write $ as $$."));
    m_form->addRow(QStringLiteral("Show only if"), m_showIf);
    for (QLineEdit *e : {m_label, m_variable, m_default, m_pattern}) connect(e, &QLineEdit::editingFinished, this, &FormDesigner::applyField);
    for (QCheckBox *b : {m_on, m_required}) connect(b, &QCheckBox::clicked, this, &FormDesigner::applyField);
    for (QComboBox *b : {m_choice, m_showIf}) connect(b, &QComboBox::activated, this, &FormDesigner::applyField);
    return w;
}

bool FormDesigner::eventFilter(QObject *watched, QEvent *e)
{
    if (watched == m_choices && e->type() == QEvent::FocusOut) applyField();
    return QWidget::eventFilter(watched, e);
}

const FormSource::Page *FormDesigner::page() const { return m_page >= 0 && m_page < int(m_source->pages().size()) ? &m_source->pages()[std::size_t(m_page)] : nullptr; }
const FormSource::Field *FormDesigner::field() const
{
    const auto *p = page();
    return p && m_field >= 0 && m_field < int(p->fields.size()) ? &p->fields[std::size_t(m_field)] : nullptr;
}

void FormDesigner::setScript(const QString &script)
{
    if (m_source && script == m_script) return;
    m_script = script;
    m_source = std::make_unique<FormSource>(script.toStdString());
    m_message->hide();
    fill();
}

bool FormDesigner::showLine(int line)
{
    for (int p = 0; p < int(m_source->pages().size()); ++p) {
        const auto &page = m_source->pages()[std::size_t(p)];
        if (line < page.first || line > page.last) continue;
        int at = p == m_page ? m_field : 0;
        for (int f = 0; f < int(page.fields.size()); ++f) if (page.fields[std::size_t(f)].line == line) at = f;
        if (p == m_page && at == m_field) return true;
        m_page = p;
        m_field = at;
        fill();
        return true;
    }
    return false;
}

void FormDesigner::commit()
{
    if (m_title->isEnabled()) emit m_title->editingFinished();
    applyField();
}

void FormDesigner::fill()
{
    const auto &pages = m_source->pages();
    m_page = qBound(-1, m_page < 0 ? 0 : m_page, int(pages.size()) - 1);
    m_stack->setCurrentIndex(pages.empty() ? 0 : 1);
    const QSignalBlocker quiet(m_pages);
    m_pages->clear();
    for (const auto &p : pages) m_pages->addItem(p.title.empty() ? q(p.id) : q(p.title));
    m_pages->setCurrentIndex(m_page);
    const auto *p = page();
    if (p) m_field = p->fields.empty() ? -1 : qBound(0, m_field, int(p->fields.size()) - 1);
    m_canvas->show(p, m_field, [this](const std::string &text) { return m_source->shown(text); });
    m_wizard->setProgram(q(m_source->programName()));
    m_filling = true;
    m_title->setText(p ? q(p->title) : QString());
    m_filling = false;
    const bool can = p && p->editable;
    m_title->setEnabled(can);
    m_removePage->setEnabled(can);
    for (QPushButton *b : m_fieldBar->findChildren<QPushButton *>()) b->setEnabled(can);
    fillProperties();
}

void FormDesigner::fillProperties()
{
    const auto *f = field();
    const bool can = f && f->editable;
    m_properties->setVisible(f != nullptr);
    m_properties->setEnabled(can);
    for (QToolButton *b : {m_up, m_down, m_remove}) b->setEnabled(can);
    if (!f) return;
    m_up->setEnabled(can && m_field > 0);
    m_down->setEnabled(can && m_field + 1 < int(page()->fields.size()));
    m_remove->setEnabled(can && page()->fields.size() > 1);
    m_filling = true;
    const FieldIR &ir = f->ir;
    const bool choice = ir.kind == "combo" || ir.kind == "radio", check = ir.kind == "check";
    m_about->setText(FormCanvas::kindName(ir.kind));
    m_label->setText(q(ir.label));
    m_variable->setText(q(ir.var));
    m_default->setText(q(ir.def));
    m_on->setChecked(ir.def == "1");
    m_required->setChecked(ir.required);
    m_required->setText(check ? QStringLiteral("Has to be ticked") : QStringLiteral("Required"));
    m_pattern->setText(q(ir.pattern));
    QStringList choices;
    m_choice->clear();
    for (const std::string &o : ir.options) choices << q(o);
    m_choice->addItems(choices);
    m_choice->setCurrentIndex(qMax(0, int(choices.indexOf(q(ir.def)))));
    m_choices->setPlainText(choices.join(u'\n'));
    m_showIf->clear();
    m_showIf->addItem(QStringLiteral("Always shown"), QString());
    for (int i = 0; i < m_field; ++i)
        if (const FieldIR &o = page()->fields[std::size_t(i)].ir; o.kind == "check") m_showIf->addItem(QStringLiteral("%1 is ticked").arg(q(o.label)), q(o.var));
    if (const QString now = q(ir.showIf); m_showIf->findData(now) < 0) m_showIf->addItem(now, now);
    m_showIf->setCurrentIndex(m_showIf->findData(q(ir.showIf)));
    m_form->setRowVisible(m_choices, choice);
    m_form->setRowVisible(m_choice, choice);
    m_form->setRowVisible(m_default, !choice && !check);
    m_form->setRowVisible(m_on, check);
    m_form->setRowVisible(m_required, !choice);
    m_form->setRowVisible(m_pattern->parentWidget(), ir.kind == "text" || ir.kind == "dir");
    m_form->setRowVisible(m_showIf, m_showIf->count() > 1);
    m_shown = typed();
    m_filling = false;
}

FieldIR FormDesigner::typed() const
{
    FieldIR f = field()->ir;
    f.label = m_label->text().toStdString();
    f.var = m_variable->text().trimmed().toStdString();
    f.required = m_required->isChecked();
    f.showIf = m_showIf->currentData().toString().toStdString();
    if (f.kind == "check") { if (m_on->isChecked() != (f.def == "1")) f.def = m_on->isChecked() ? "1" : "0"; return f; }
    if (f.kind == "text" || f.kind == "dir") {
        f.def = m_default->text().toStdString();
        f.pattern = m_pattern->text().toStdString();
        return f;
    }
    f.options.clear();
    for (const QString &c : m_choices->toPlainText().split(u'\n')) if (!c.trimmed().isEmpty()) f.options.push_back(c.trimmed().replace(u'|', u'/').toStdString());
    const std::string chosen = m_choice->currentText().toStdString();
    if (chosen != (f.def.empty() && !field()->ir.options.empty() ? field()->ir.options.front() : f.def)) f.def = chosen;
    if (std::find(f.options.begin(), f.options.end(), f.def) == f.options.end()) f.def.clear();   // then it is the first
    return f;
}

bool FormDesigner::same(const FieldIR &a, const FieldIR &b)
{
    return a.label == b.label && a.var == b.var && a.def == b.def && a.pattern == b.pattern && a.options == b.options && a.required == b.required && a.showIf == b.showIf;
}

void FormDesigner::applyField()
{
    if (m_filling || !field() || !field()->editable) return;
    const FieldIR now = typed();
    if (!same(now, m_shown)) ask(m_source->change(m_page, m_field, now));
    else m_message->hide();
}

// The script comes back through setScript() while `changed` is emitted.
bool FormDesigner::ask(const FormSource::Change &change)
{
    if (change.ok()) {
        emit changed(change.edits);
        if (field()) emit lineWanted(field()->line);
        return true;
    }
    m_message->setText(q(change.error));
    ui_style::Callout::apply(m_message, ui_style::Tone::Warning);
    m_message->show();
    return false;
}

} // namespace updraft::ide_ui
