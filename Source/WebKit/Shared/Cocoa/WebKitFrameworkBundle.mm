/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "WebKitFrameworkBundle.h"

#import <Foundation/Foundation.h>
#import <array>
#import <objc/runtime.h>

@interface WKFrameworkBundleFinder : NSObject
@end

@implementation WKFrameworkBundleFinder
@end

namespace WebKit {

const char* webKitSharedImagePath()
{
    return class_getImageName(WKFrameworkBundleFinder.class);
}

static RetainPtr<NSString> enclosingFrameworkPath(RetainPtr<NSString> path)
{
    while ([path length] > 1 && ![[path pathExtension] isEqualToString:@"framework"])
        path = [path stringByDeletingLastPathComponent];
    if (![[path pathExtension] isEqualToString:@"framework"])
        return nil;
    return path;
}

RetainPtr<NSBundle> webKitFrameworkBundle()
{
    RetainPtr imagePath = adoptNS([[NSString alloc] initWithUTF8String:webKitSharedImagePath()]);
    RetainPtr sharedFramework = enclosingFrameworkPath(imagePath);
    if ([[sharedFramework lastPathComponent] isEqualToString:@"WebKit.framework"])
        return [NSBundle bundleWithPath:sharedFramework.get()];

    // Installs put WebKitShared in PrivateFrameworks, next to Frameworks, and build directories put the frameworks side
    // by side. Frameworks comes first so that a PrivateFrameworks link to WebKit doesn't replace its canonical path.
    RetainPtr directory = [sharedFramework stringByDeletingLastPathComponent];
    std::array<RetainPtr<NSString>, 2> candidates {
        [[[directory stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"Frameworks"] stringByAppendingPathComponent:@"WebKit.framework"],
        [directory stringByAppendingPathComponent:@"WebKit.framework"],
    };
    for (auto& candidate : candidates) {
        if (RetainPtr bundle = [NSBundle bundleWithPath:candidate.get()])
            return bundle;
    }
    RELEASE_ASSERT_NOT_REACHED();
}

} // namespace WebKit
