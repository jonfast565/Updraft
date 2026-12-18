// Native macOS LaunchServices: register an app bundle and choose which app opens a file type.
// Compiled with ARC (see CMakeLists.txt). Only used outside sandboxes; tests/native/tst_native_mac.cpp exercises it.
#include "Platform.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace updraft::uds {

namespace {

UTType *typeFor(const QString &ext)
{
    const QString bare = ext.startsWith(u'.') ? ext.mid(1) : ext;
    // A type declared by an installed app, else a dynamic type for the extension (enough to record a default).
    return [UTType typeWithFilenameExtension:bare.toNSString()];
}

} // namespace

bool macRegisterApp(const QString &appPath, QString *err)
{
    static const QString lsregister = QStringLiteral(
        "/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister");
    return runServiceControl(lsregister, {QStringLiteral("-f"), appPath}, err);
}

QString macDefaultHandler(const QString &ext)
{
    @autoreleasepool {
        UTType *type = typeFor(ext);
        if (!type) return {};
        NSURL *app = [[NSWorkspace sharedWorkspace] URLForApplicationToOpenContentType:type];
        if (!app) return {};
        NSString *bundleId = [NSBundle bundleWithURL:app].bundleIdentifier;
        return bundleId ? QString::fromNSString(bundleId) : QString();
    }
}

bool macSetDefaultHandler(const QString &ext, const QString &bundleId, QString *err, bool *pending)
{
    if (pending) *pending = false;
    @autoreleasepool {
        UTType *type = typeFor(ext);
        NSURL *app = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:bundleId.toNSString()];
        if (!type) { if (err) *err = QStringLiteral("no content type for %1").arg(ext); return false; }
        if (!app) { if (err) *err = QStringLiteral("no application with bundle id %1 is registered (macOS ignores apps in temporary folders)").arg(bundleId); return false; }

        __block bool finished = false;
        __block NSString *failure = nil;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [[NSWorkspace sharedWorkspace] setDefaultApplicationAtURL:app toOpenContentType:type completionHandler:^(NSError *e) {
            failure = e ? [e.localizedDescription copy] : nil;
            finished = true;
            dispatch_semaphore_signal(done);
        }];
        const NSTimeInterval timeout = 20;
        if ([NSThread isMainThread]) {
            // The completion may be delivered on the main queue: keep the run loop turning instead of blocking it.
            NSDate *until = [NSDate dateWithTimeIntervalSinceNow:timeout];
            while (!finished && [until timeIntervalSinceNow] > 0)
                [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        } else {
            dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, int64_t(timeout * NSEC_PER_SEC)));
        }
        if (!finished) {
            // No answer in time. Usually macOS is showing the user a confirmation ("Do you want to change the default
            // app…?"): the change happens when they confirm, so this is not a failure.
            if (macDefaultHandler(ext) == bundleId) return true;
            if (pending) { *pending = true; return true; }
            if (err) *err = QStringLiteral("macOS did not confirm the default app for %1 in time").arg(ext);
            return false;
        }
        if (failure) {
            if (err) *err = QStringLiteral("cannot make %1 the default app for %2: %3").arg(bundleId, ext, QString::fromNSString(failure));
            return false;
        }
        return true;
    }
}

} // namespace updraft::uds
