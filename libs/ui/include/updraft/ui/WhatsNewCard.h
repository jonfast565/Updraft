#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/ProductView.h"
#include "updraft/ui_style/Parts.h"

#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTextBrowser>

#include <functional>

namespace updraft::ui {

// The selected product's release that is downloaded and waits: what is new in it, and install now, later or not at all.
class UPDRAFT_UI_EXPORT WhatsNewCard : public ui_style::Card {
    Q_OBJECT
public:
    explicit WhatsNewCard(QWidget *parent = nullptr);
    void present(const ProductView &product, bool hasWindow);   // `hasWindow`: the agent has a maintenance window
    void setBusy(bool busy);      // from a click until the agent answers

    QString title() const { return m_title->text(); }
    QString info() const { return m_info->text(); }
    QTextBrowser *notes() const { return m_notes; }
    QPushButton *nowButton() const { return m_now; }
    QPushButton *laterButton() const { return m_later; }
    QPushButton *skipButton() const { return m_skip; }
    QAction *windowAction() const { return m_inWindow; }
    QAction *timeAction() const { return m_atTime; }
    // Links in release notes open here (tests replace it); only http(s) and mailto links are followed.
    std::function<void(const QUrl &)> openLink;

signals:
    void installNow();
    void installInWindow();
    void pickTime();
    void skipVersion();

private:
    void setWords(const ProductView &product);
    void setNotes(const QString &markdown);
    void setButtons(const QJsonObject &pending, bool hasWindow);
    void refreshEnabled();
    void follow(const QUrl &link) const;

    QLabel *m_title, *m_info;
    QTextBrowser *m_notes;
    QString m_shown;             // the notes on show, so a refresh does not scroll them back
    QPushButton *m_now, *m_later, *m_skip;
    QMenu m_laterMenu;
    QAction *m_inWindow, *m_atTime;
    bool m_open = true, m_busy = false;   // m_open: the release can still be decided about
};

} // namespace updraft::ui
