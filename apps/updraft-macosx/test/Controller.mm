#include "../window/Controller.h"

#include "../window/MainView.h"
#include "Controller+Snap.h"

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
    [m_view showPrograms];
}

@end
