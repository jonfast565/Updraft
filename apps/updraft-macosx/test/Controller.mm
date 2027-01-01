#import "../window/Controller.h"

#import "../window/MainView.h"
#import "Controller+Snap.h"

#include <cstdio>
#include <cstdlib>

@implementation Controller (Snap)

- (MainView*)view
{
    return m_view;
}

- (void)endNow
{
    m_contents->endProgram(*m_programs);
    [m_view showLive:updraft::legacy::Contents::Tab::Programs];
}

@end
