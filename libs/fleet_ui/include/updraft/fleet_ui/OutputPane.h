#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonArray>
#include <QPlainTextEdit>

namespace updraft::fleet_ui {

// What a script or an installer printed, as the fleet server pages it ({seq, stream, data} chunks). Plain text, never
// markup; stderr in the warning tone, redrawn when the palette changes. It follows the end unless the reader scrolled up.
class UPDRAFT_FLEET_UI_EXPORT OutputPane : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit OutputPane(const QString &accessibleName, QWidget *parent = nullptr);
    void append(const QJsonArray &chunks);
    void reset();

protected:
    void changeEvent(QEvent *e) override;

private:
    void render(const QJsonArray &chunks);
    QJsonArray m_chunks;
};

} // namespace updraft::fleet_ui
