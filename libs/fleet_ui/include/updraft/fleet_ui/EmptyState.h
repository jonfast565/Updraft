#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Icons.h"

#include <QLabel>
#include <QPushButton>
#include <QWidget>

namespace updraft::fleet_ui {

// A round glyph, a bold title and one muted line, optionally with one button: the same empty state the agent window uses.
class UPDRAFT_FLEET_UI_EXPORT EmptyState : public QWidget {
    Q_OBJECT
public:
    EmptyState(ui_style::Glyph glyph, const QString &title, const QString &text, const QString &action = {}, QWidget *parent = nullptr);
    QPushButton *button() const { return m_button; }
    void setTexts(const QString &title, const QString &text);

protected:
    void changeEvent(QEvent *e) override;

private:
    void refreshIcon();
    ui_style::Glyph m_glyph;
    QLabel *m_icon, *m_title, *m_text;
    QPushButton *m_button = nullptr;
};

} // namespace updraft::fleet_ui
