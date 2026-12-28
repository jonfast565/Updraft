// Native macOS LaunchServices: register an app bundle and choose which app opens a file type.
// Compiled with ARC (see CMakeLists.txt). Only used outside sandboxes; tests/native/TstNativeMac.mm exercises it.
#include "LaunchServices.h"
#include "SystemCommand.h"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace updraft::uds
{

namespace
{

NSString* ns(const std::string& s)
{
    return [NSString stringWithUTF8String:s.c_str()] ?: @"";
}

std::string utf8(NSString* s)
{
    return s ? std::string(s.UTF8String) : std::string();
}

UTType* typeFor(const std::string& ext)
{
    const std::string bare = !ext.empty() && ext.front() == '.' ? ext.substr(1) : ext;

    // A type declared by an installed app, else a dynamic type for the extension (enough to record a default).
    return [UTType typeWithFilenameExtension:ns(bare)];
}

} // namespace

bool LaunchServices::nativeRegister(const std::string& appPath, std::string* err)
{
    static const std::string lsregister =
        "/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister";

    return SystemCommand::run(lsregister, { "-f", appPath }, err);
}

std::string LaunchServices::nativeDefault(const std::string& ext)
{
    @autoreleasepool
    {
        UTType* type = typeFor(ext);

        if (!type)
        {
            return {};
        }

        NSURL* app = [[NSWorkspace sharedWorkspace] URLForApplicationToOpenContentType:type];

        if (!app)
        {
            return {};
        }

        return utf8([NSBundle bundleWithURL:app].bundleIdentifier);
    }
}

// No answer in time. Usually macOS is showing the user a confirmation ("Do you want to change the default app…?"): the
// change happens when they confirm, so this is not a failure.
bool LaunchServices::withoutAnswer(const std::string& ext, const std::string& bundleId, std::string* err, bool* pending)
{
    if (nativeDefault(ext) == bundleId)
    {
        return true;
    }

    if (pending)
    {
        *pending = true;

        return true;
    }

    if (err)
    {
        *err = "macOS did not confirm the default app for " + ext + " in time";
    }

    return false;
}

bool LaunchServices::nativeSetDefault(const std::string& ext, const std::string& bundleId, std::string* err,
                                      bool* pending)
{
    if (pending)
    {
        *pending = false;
    }

    @autoreleasepool
    {
        UTType* type = typeFor(ext);
        NSURL* app = [[NSWorkspace sharedWorkspace] URLForApplicationWithBundleIdentifier:ns(bundleId)];

        if (!type)
        {
            if (err)
            {
                *err = "no content type for " + ext;
            }

            return false;
        }

        if (!app)
        {
            if (err)
            {
                *err = "no application with bundle id " + bundleId +
                       " is registered (macOS ignores apps in temporary folders)";
            }

            return false;
        }

        __block bool finished = false;
        __block NSString* failure = nil;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);

        [[NSWorkspace sharedWorkspace] setDefaultApplicationAtURL:app
                                                toOpenContentType:type
                                                completionHandler:^(NSError* e) {
                                                  failure = e ? [e.localizedDescription copy] : nil;
                                                  finished = true;
                                                  dispatch_semaphore_signal(done);
                                                }];

        const NSTimeInterval timeout = 20;
        if ([NSThread isMainThread])
        {
            // The completion may be delivered on the main queue: keep the run loop turning instead of blocking it.
            NSDate* until = [NSDate dateWithTimeIntervalSinceNow:timeout];
            while (!finished && [until timeIntervalSinceNow] > 0)
            {
                [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode
                                         beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
            }
        }
        else
        {
            dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, int64_t(timeout * NSEC_PER_SEC)));
        }

        if (!finished)
        {
            return withoutAnswer(ext, bundleId, err, pending);
        }

        if (failure)
        {
            if (err)
            {
                *err = "cannot make " + bundleId + " the default app for " + ext + ": " + utf8(failure);
            }

            return false;
        }

        return true;
    }
}

} // namespace updraft::uds
