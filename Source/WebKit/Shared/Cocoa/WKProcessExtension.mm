/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#import "Logging.h"
// FIXME: Remove "|| PLATFORM(MAC)" once EXTENSIONKIT is enabled on MacOS.
#if USE(EXTENSIONKIT) || PLATFORM(MAC)
#import "WKProcessExtension.h"

#import <wtf/RetainPtr.h>

static RetainPtr<WKProcessExtension>& sharedInstance()
{
    static NeverDestroyed<RetainPtr<WKProcessExtension>> instance;
    return instance.get();
}

@implementation WKGrant
- (void)invalidateGrant
{
    RELEASE_LOG_FAULT(Process, "-[WKGrant invalidateGrant] should never be called");
}
@end

@implementation WKProcessExtension
+ (WKProcessExtension*) sharedInstance
{
    return sharedInstance().get();
}

- (void)setSharedInstance:(WKProcessExtension*)instance
{
    sharedInstance() = instance;
}

- (id)grant:(NSString*)domain name:(NSString*)name
{
    return nil;
}

- (void)lockdownSandbox:(NSString*)version
{
}
@end

// FIXME: Remove "|| PLATFORM(MAC)" once EXTENSIONKIT is enabled on MacOS.
#endif // USE(EXTENSIONKIT) || PLATFORM(MAC)
