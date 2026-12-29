#include "updraft/help_ui/SystemHelp.h"

#include <QDir>
#include <QFileInfo>

#import <AppKit/AppKit.h>

namespace updraft::help_ui
{

// Tips shows only books of apps in an Applications folder. Asked for one elsewhere it opens without a word about it, so
// a program that runs from a build folder has to use our window.
bool SystemHelp::open(const QString& topic)
{
    NSBundle* app = [NSBundle mainBundle];
    NSString* book = [app objectForInfoDictionaryKey:@"CFBundleHelpBookName"];
    NSString* folder = [app objectForInfoDictionaryKey:@"CFBundleHelpBookFolder"];

    const QString path = QFileInfo(QString::fromNSString(app.bundlePath)).canonicalFilePath();
    const bool installed = path.startsWith(u"/Applications/") || path.startsWith(QDir::homePath() + u"/Applications/");
    if (!book || !folder || !installed)
    {
        return false;
    }

    const QString pages = QString::fromNSString(app.resourcePath) + u'/' + QString::fromNSString(folder) +
                          QStringLiteral("/Contents/Resources/en.lproj/index.html");
    if (!QFileInfo::exists(pages))
    {
        return false;
    }

    [[NSHelpManager sharedHelpManager] openHelpAnchor:topic.toNSString() inBook:book];
    return true;
}

} // namespace updraft::help_ui
