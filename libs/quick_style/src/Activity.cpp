#include "updraft/quick_style/Activity.h"

#include "updraft/ui_style/Working.h"

namespace updraft::quick_style
{

Activity::Activity(QObject* parent)
    : QObject(parent)
{
    connect(ui_style::Working::instance(), &ui_style::Working::changed, this, &Activity::changed);
}

bool Activity::on() const
{
    return ui_style::Working::instance()->on();
}

} // namespace updraft::quick_style
