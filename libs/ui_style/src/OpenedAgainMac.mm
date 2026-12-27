#include "UpdraftOpenedAgain.h"
#include "updraft/ui_style/OpenedAgain.h"

#include <QTimer>
#include <AppKit/AppKit.h>

@implementation UpdraftOpenedAgain

- (instancetype)initWith:(QObject*)context show:(std::function<void()>)show
{
    self = [super init];

    if (self)
    {
        m_context = context;
        m_show = std::move(show);
    }

    return self;
}

- (void)opened:(NSAppleEventDescriptor*)event reply:(NSAppleEventDescriptor*)reply
{
    if (m_context)
    {
        m_show();
    }
}

@end

namespace updraft::ui_style
{

// Once the event loop runs: when it starts, AppKit puts its own handler there.
void OpenedAgain::tell(QObject* context, std::function<void()> show)
{
    const auto listen = [context, show = std::move(show)]
    {
        static UpdraftOpenedAgain* listener = nil; // the manager doesn't keep it
        listener = [[UpdraftOpenedAgain alloc] initWith:context show:show];
        [NSAppleEventManager.sharedAppleEventManager setEventHandler:listener
                                                         andSelector:@selector(opened:reply:)
                                                       forEventClass:kCoreEventClass
                                                          andEventID:kAEReopenApplication];
    };

    QTimer::singleShot(0, context, listen);
}

} // namespace updraft::ui_style
