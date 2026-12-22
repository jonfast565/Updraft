#pragma once
#include "updraft/ui_style/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace updraft::fleet_ui {

// The pieces the account dialogs share.
class DialogParts {
public:
    static QLineEdit *field(const QString &name, QLineEdit::EchoMode mode = QLineEdit::Normal)
    {
        auto *e = new QLineEdit;
        e->setAccessibleName(name);
        e->setPlaceholderText(name);
        e->setEchoMode(mode);
        return e;
    }
    static QLabel *text(const QString &text = {}, bool muted = false)   // plain: some of it comes from a server
    {
        auto *l = new QLabel(text);
        l->setWordWrap(true);
        l->setTextFormat(Qt::PlainText);
        if (muted) l->setProperty("muted", true);
        return l;
    }
    static QPushButton *button(const QString &text, bool primary = false)
    {
        auto *b = new QPushButton(text);
        b->setAutoDefault(false);
        if (primary) b->setObjectName(QStringLiteral("primary"));
        return b;
    }
    static QHBoxLayout *right(std::initializer_list<QWidget *> widgets)
    {
        auto *l = new QHBoxLayout;
        l->addStretch(1);
        for (QWidget *w : widgets) l->addWidget(w);
        return l;
    }
    static QLabel *callout()
    {
        QLabel *l = text();
        l->setObjectName(QStringLiteral("callout"));
        l->setMargin(8);
        l->hide();
        return l;
    }
    static void say(QLabel *callout, const QString &text, ui_style::Tone tone = ui_style::Tone::Danger)
    {
        callout->setStyleSheet(ui_style::calloutStyle(tone, callout->palette()));
        callout->setText(text);
        callout->setVisible(!text.isEmpty());
    }
    // The server's reason, or words for when there is none.
    static QString reason(int status, const QString &message)
    {
        if (status == 0) return QStringLiteral("Can't reach the fleet server.");
        QString m = message.isEmpty() ? QStringLiteral("The server refused it (%1).").arg(status) : message;
        m[0] = m[0].toUpper();
        return m.endsWith(u'.') ? m : m + u'.';
    }
};

} // namespace updraft::fleet_ui
