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
#import "WKImmersiveEnvironmentInternal.h"

#import <wtf/RetainPtr.h>

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
#import "UIKitSPI.h"
#import "WKPanoramaEnvironmentView.h"
#endif

@implementation WKImmersiveEnvironment {
    RetainPtr<WKFrameInfo> _sourceFrame;
#if ENABLE(MODEL_ELEMENT_IMMERSIVE)
    RetainPtr<UIView> _environmentView;
#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    RetainPtr<CGImageRef> _image;
    RetainPtr<NSNumber> _focalLengthIn35mm;
    RetainPtr<NSString> _imageIdentifier;
#if HAVE(PANORAMA_ENVIRONMENT)
    RetainPtr<id> _panoramaState;
#endif
#endif
    uint64_t _contextID;
    pid_t _processIdentifier;
#endif
}

#if ENABLE(MODEL_ELEMENT_IMMERSIVE)

- (instancetype)_initWithContextID:(WebCore::LayerHostingContextIdentifier)contextID processIdentifier:(pid_t)processIdentifier frameInfo:(WKFrameInfo *)frameInfo
{
    if (!(self = [super init]))
        return nil;

    _sourceFrame = frameInfo;
    _contextID = contextID.toUInt64();
    _processIdentifier = processIdentifier;

    return self;
}

#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
- (instancetype)_initWithImage:(CGImageRef)image focalLengthIn35mm:(NSNumber *)focalLengthIn35mm imageIdentifier:(NSString *)imageIdentifier frameInfo:(WKFrameInfo *)frameInfo
{
    if (!(self = [super init]))
        return nil;

    _sourceFrame = frameInfo;
    _image = image;
    _focalLengthIn35mm = focalLengthIn35mm;
    _imageIdentifier = adoptNS([imageIdentifier copy]);

    return self;
}

#endif

- (UIView *)_environmentView
{
#if ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    if (_image && !_environmentView) {
#if HAVE(PANORAMA_ENVIRONMENT)
        _environmentView = adoptNS([[WKPanoramaEnvironmentView alloc] initWithEnvironment:self]);
#else
        _environmentView = adoptNS([[UIView alloc] initWithFrame:CGRectZero]);
#endif
    }
#endif
    if (!_environmentView) {
        RetainPtr environmentView = adoptNS([[UIView alloc] initWithFrame:CGRectZero]);
        RetainPtr remoteModelView = adoptNS([[_UIRemoteView alloc] initWithFrame:CGRectZero pid:_processIdentifier contextID:_contextID]);
        [environmentView addSubview:remoteModelView.get()];
        // To match the assumptions made in ModelProcessModelPlayerProxy.mm, the frame of the model view must stay zero, and be centered inside its container.
        // This ensures that the model is correctly placed at the world's origin when the client puts the view inside their Immersive Space.
        [remoteModelView setFrame:CGRectZero];
        [remoteModelView setAutoresizingMask:(UIViewAutoresizingNone | UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleTopMargin | UIViewAutoresizingFlexibleRightMargin | UIViewAutoresizingFlexibleBottomMargin)];
        _environmentView = WTF::move(environmentView);
    }
    return _environmentView.get();
}

#if ENABLE(IMAGE_ELEMENT_IMMERSIVE) && HAVE(PANORAMA_ENVIRONMENT)
- (id)_panoramaState
{
    return _panoramaState.get();
}

- (void)_setPanoramaState:(id)panoramaState
{
    _panoramaState = panoramaState;
}
#endif

#endif

#if PLATFORM(VISION)
- (CGImageRef)_immersiveImage
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) && ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    return _image.get();
#else
    return nil;
#endif
}

- (NSNumber *)_immersiveFocalLengthIn35mm
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) && ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    return _focalLengthIn35mm.get();
#else
    return nil;
#endif
}

- (NSString *)_immersiveImageIdentifier
{
#if ENABLE(MODEL_ELEMENT_IMMERSIVE) && ENABLE(IMAGE_ELEMENT_IMMERSIVE)
    return _imageIdentifier.get();
#else
    return nil;
#endif
}
#endif

- (WKFrameInfo *)sourceFrame
{
    return _sourceFrame.get();
}

@end
