// +--------------------------------------------------------------------------------------------------+
// | File:        UpdraftOpenedAgain.h                                                                |
// | Description: The class UpdraftOpenedAgain                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QPointer>
#include <AppKit/AppKit.h>
#include <QObject>
#include <functional>

@interface UpdraftOpenedAgain : NSObject
{
    QPointer<QObject> m_context;
    std::function<void()> m_show;
}
- (instancetype)initWith:(QObject*)context show:(std::function<void()>)show;
- (void)opened:(NSAppleEventDescriptor*)event reply:(NSAppleEventDescriptor*)reply;
@end
