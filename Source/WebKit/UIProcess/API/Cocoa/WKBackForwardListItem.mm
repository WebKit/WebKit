/*
 * Copyright (C) 2013 Apple Inc. All rights reserved.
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
#import "WKBackForwardListItemInternal.h"

#import "WKNSURLExtras.h"
#import <wtf/AlignedStorage.h>

@implementation WKBackForwardListItem {
    AlignedStorage<WebKit::WebBackForwardListItem> _item;
}

WK_OBJECT_DISABLE_DISABLE_KVC_IVAR_ACCESS;

WK_OBJECT_DEALLOC_ON_MAIN_THREAD(WKBackForwardListItem);

- (void)dealloc
{
    protect(*_item)->~WebBackForwardListItem();

    [super dealloc];
}

- (NSURL *)URL
{
    return [NSURL _web_URLWithWTFString:_item->url()];
}

- (NSString *)title
{
    Ref item = *_item;
    if (!item->title())
        return nil;

    return item->title().createNSString().autorelease();
}

- (NSURL *)initialURL
{
    return [NSURL _web_URLWithWTFString:_item->originalURL()];
}

- (WebKit::WebBackForwardListItem&)_item
{
    return *_item;
}

- (CGImageRef)_copySnapshotForTesting CF_RETURNS_RETAINED
{
    if (RefPtr snapshot = _item->snapshot())
        return snapshot->asImageForTesting().leakRef();
    return nullptr;
}

- (BOOL)_isSnapshotVolatileForTesting
{
#if HAVE(IOSURFACE)
    if (RefPtr snapshot = _item->snapshot())
        return snapshot->isVolatileForTesting();
#endif
    return NO;
}

- (BOOL)_hasSnapshotSurfaceForTesting
{
#if HAVE(IOSURFACE)
    if (RefPtr snapshot = _item->snapshot())
        return !!snapshot->surface();
#endif
    return NO;
}

- (NSString *)_loggingStringForTesting
{
    return protect(*_item)->loggingString().createNSString().autorelease();
}

- (CGPoint)_scrollPosition
{
    Ref frameState = protect(*_item)->mainFrameState();
    return CGPointMake(frameState->scrollPosition.x(), frameState->scrollPosition.y());
}

- (BOOL)_wasCreatedByJSWithoutUserInteraction
{
    return _item->wasCreatedByJSWithoutUserInteraction();
}

#pragma mark WKObject protocol implementation

- (API::Object&)_apiObject
{
    return *_item;
}

@end

@implementation WKBackForwardListItem (NonCpp)

- (uint64_t)_identifier
{
    return _item->identifier().object().toUInt64();
}

- (uint64_t)_identifierProcess
{
    return _item->identifier().processIdentifier().toUInt64();
}

@end
