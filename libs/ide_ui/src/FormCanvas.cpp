#include "updraft/ide_ui/FormCanvas.h"

#include "updraft/ui_style/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTimer>

namespace updraft::ide_ui {

using uds::FormSource;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
const char *const kinds[][2] = {{"text", "Text"}, {"check", "Checkbox"}, {"dir", "Folder"}, {"combo", "Dropdown"}, {"radio", "Choice"}};
}

QString FormCanvas::kindName(const std::string &kind)
{
    for (const auto &k : kinds) if (kind == k[0]) return QLatin1String(k[1]);
    return q(kind);
}

FieldRow::FieldRow(const FormSource::Field &field, int labelWidth, QWidget *parent) : QFrame(parent)
{
    const uds::FieldIR &f = field.ir;
    setObjectName(QStringLiteral("fieldRow"));
    setFocusPolicy(Qt::StrongFocus);
    QString about = FormCanvas::kindName(f.kind) + QStringLiteral(": ") + q(f.label);
    if (f.required) about += QStringLiteral(", required");
    setAccessibleName(about);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(10, 7, 10, 7);
    l->setSpacing(4);
    l->addWidget(f.kind == "check" ? control(f) : labelled(f, labelWidth));
    QStringList notes;
    if (!f.showIf.empty()) notes << QStringLiteral("Only if %1 is ticked").arg(q(f.showIf));
    if (!field.editable) notes << QStringLiteral("Edit in the script");
    if (!notes.isEmpty()) {
        auto *note = new QLabel(notes.join(QStringLiteral(" · ")));
        note->setProperty("muted", true);
        note->setTextFormat(Qt::PlainText);
        l->addWidget(note);
        setAccessibleDescription(note->text());
    }
    for (QWidget *w : findChildren<QWidget *>()) {   // they only show what it will look like
        w->setAttribute(Qt::WA_TransparentForMouseEvents);
        w->setFocusPolicy(Qt::NoFocus);
        if (w->accessibleName().isEmpty()) w->setAccessibleName(q(f.label));
    }
    restyle();
}

QWidget *FieldRow::labelled(const uds::FieldIR &f, int labelWidth)
{
    auto *label = new QLabel(q(f.label) + (f.required ? QStringLiteral(" *") : QString()));
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setFixedWidth(labelWidth);
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(label);
    l->addWidget(control(f), 1);
    return w;
}

QWidget *FieldRow::control(const uds::FieldIR &f)
{
    if (f.kind == "check") {
        auto *box = new QCheckBox(q(f.label) + (f.required ? QStringLiteral(" *") : QString()));
        box->setChecked(f.def == "1");
        return box;
    }
    if (f.kind == "combo") {
        auto *box = new QComboBox;
        for (const std::string &o : f.options) box->addItem(q(o));
        box->setCurrentIndex(qMax(0, box->findText(q(f.def))));
        return box;
    }
    auto *w = new QWidget;
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    if (f.kind == "radio") {
        for (std::size_t i = 0; i < f.options.size(); ++i) {
            auto *b = new QRadioButton(q(f.options[i]));
            b->setChecked(f.def.empty() ? i == 0 : f.options[i] == f.def);
            l->addWidget(b);
        }
        l->addStretch(1);
        return w;
    }
    auto *edit = new QLineEdit(q(f.def));
    edit->setCursorPosition(0);
    l->addWidget(edit, 1);
    if (f.kind == "dir") l->addWidget(new QPushButton(QStringLiteral("Browse…")));
    return w;
}

void FieldRow::setPicked(bool picked)
{
    if (picked == m_picked) return;
    m_picked = picked;
    restyle();
}

void FieldRow::restyle()
{
    m_styling = true;
    const QColor accent = ui_style::toneColor(ui_style::Tone::Accent, window()->palette());
    QColor tint = accent;
    tint.setAlphaF(0.12f);
    const QString border = m_picked ? ui_style::css(accent) : QStringLiteral("transparent");
    const QString back = m_picked ? ui_style::css(tint) : QStringLiteral("transparent");
    setStyleSheet(QStringLiteral("QFrame#fieldRow { border: 2px solid %1; border-radius: 7px; background: %2; }").arg(border, back));
    m_styling = false;
}

void FieldRow::changeEvent(QEvent *e)
{
    QFrame::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && !m_styling) QTimer::singleShot(0, this, &FieldRow::restyle);   // the window has its new palette then
}

void FieldRow::mousePressEvent(QMouseEvent *) { setFocus(); emit pressed(); }

void FieldRow::focusInEvent(QFocusEvent *e)
{
    QFrame::focusInEvent(e);
    emit pressed();
}

void FieldRow::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Up) emit step(-1);
    else if (e->key() == Qt::Key_Down) emit step(1);
    else if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) emit removeRequested();
    else QFrame::keyPressEvent(e);
}

FormCanvas::FormCanvas(QWidget *parent) : QScrollArea(parent)
{
    setAccessibleName(QStringLiteral("Fields of the page"));
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    viewport()->setAutoFillBackground(false);
    auto *inside = new QWidget;
    inside->setAutoFillBackground(false);
    m_layout = new QVBoxLayout(inside);
    m_layout->setContentsMargins(8, 8, 8, 8);
    m_layout->setSpacing(2);
    m_layout->addStretch(1);
    setWidget(inside);
    inside->setAutoFillBackground(false);   // setWidget() turned it on
}

void FormCanvas::show(const FormSource::Page *page, int picked, const std::function<std::string(const std::string &)> &shown)
{
    m_fields = page ? page->fields : std::vector<FormSource::Field>();
    for (FormSource::Field &f : m_fields) {
        f.ir.label = shown(f.ir.label);
        f.ir.def = shown(f.ir.def);
    }
    m_picked = picked >= 0 && picked < int(m_fields.size()) ? picked : -1;
    m_stale = true;
    QTimer::singleShot(0, this, &FormCanvas::refresh);
}

void FormCanvas::refresh()
{
    if (!m_stale) return;
    m_stale = false;
    const bool focused = std::any_of(m_rows.begin(), m_rows.end(), [](const FieldRow *r) { return r->hasFocus(); });
    for (FieldRow *r : std::as_const(m_rows)) r->disconnect(this);   // all of them first: hiding one gives its focus to the next
    for (FieldRow *r : std::as_const(m_rows)) { r->hide(); r->deleteLater(); }
    m_rows.clear();
    const int width = labelWidth();
    for (int i = 0; i < int(m_fields.size()); ++i) {
        auto *row = new FieldRow(m_fields[std::size_t(i)], width);
        connect(row, &FieldRow::pressed, this, [this, i] { if (i != m_picked) { pick(i); emit pickedChanged(i); } });
        connect(row, &FieldRow::step, this, [this, i](int by) { if (const int to = i + by; to >= 0 && to < m_rows.size()) m_rows[to]->setFocus(); });
        connect(row, &FieldRow::removeRequested, this, &FormCanvas::removeRequested);
        m_layout->insertWidget(i, row);
        row->show();
        m_rows << row;
    }
    pick(m_picked);
    if (focused && m_picked >= 0) m_rows[m_picked]->setFocus();
}

void FormCanvas::pick(int field)
{
    m_picked = field >= 0 && field < int(m_fields.size()) ? field : -1;
    if (m_stale) return;
    for (int i = 0; i < m_rows.size(); ++i) m_rows[i]->setPicked(i == m_picked);
    reveal();
}

int FormCanvas::labelWidth() const
{
    int widest = 40;
    for (const auto &f : m_fields) if (f.ir.kind != "check") widest = qMax(widest, fontMetrics().horizontalAdvance(q(f.ir.label) + QStringLiteral(" *")) + 6);
    return qMin(widest, 160);
}

void FormCanvas::reveal()
{
    if (!m_stale && m_picked >= 0 && m_picked < m_rows.size()) ensureWidgetVisible(m_rows[m_picked], 0, 8);
}

void FormCanvas::resizeEvent(QResizeEvent *e)
{
    QScrollArea::resizeEvent(e);
    QTimer::singleShot(0, this, &FormCanvas::reveal);
}

bool FormCanvas::eventFilter(QObject *watched, QEvent *e)
{
    if (watched == widget() && e->type() == QEvent::Resize) QTimer::singleShot(0, this, &FormCanvas::reveal);
    return QScrollArea::eventFilter(watched, e);
}

} // namespace updraft::ide_ui
