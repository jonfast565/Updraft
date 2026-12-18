#include "updraft/ui_style/Layouts.h"

#include <QLayout>
#include <QWidget>
#include <memory>

namespace updraft::ui_style {

void Layouts::clear(QLayout *layout)
{
    while (QLayoutItem *raw = layout->takeAt(0)) {
        const std::unique_ptr<QLayoutItem> item(raw);
        delete item->widget();
    }
}

} // namespace updraft::ui_style
