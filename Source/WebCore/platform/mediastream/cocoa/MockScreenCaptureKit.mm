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
#import "MockScreenCaptureKit.h"

#if HAVE(SCREEN_CAPTURE_KIT) && HAVE(WINDOW_CAPTURE)

#import "CaptureDevice.h"
#import "Color.h"
#import "FloatSize.h"
#import "GraphicsContext.h"
#import "ImageBuffer.h"
#import "ImageTransferSessionVT.h"
#import "IntSize.h"
#import "MediaUtilities.h"
#import "MockRealtimeMediaSourceCenter.h"
#import "MockRealtimeVideoSourceCocoa.h"
#import "VideoFrame.h"
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <wtf/BlockPtr.h>
#import <wtf/MonotonicTime.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/OSObjectPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>

#import <pal/cf/CoreMediaSoftLink.h>
#import <pal/mac/ScreenCaptureKitSoftLink.h>

@interface WebCoreMockSCWindow : NSObject {
    CGWindowID _windowID;
    RetainPtr<NSString> _title;
    CGRect _frame;
}
- (instancetype)initWithWindowID:(CGWindowID)windowID title:(NSString *)title frame:(CGRect)frame;
- (CGWindowID)windowID;
- (NSString *)title;
- (CGRect)frame;
@end

@implementation WebCoreMockSCWindow
- (instancetype)initWithWindowID:(CGWindowID)windowID title:(NSString *)title frame:(CGRect)frame
{
    self = [super init];
    if (!self)
        return self;

    _windowID = windowID;
    _title = title;
    _frame = frame;
    return self;
}

- (CGWindowID)windowID
{
    return _windowID;
}

- (NSString *)title
{
    return _title;
}

- (CGRect)frame
{
    return _frame;
}
@end

@interface WebCoreMockSCContentFilter : NSObject {
    RetainPtr<WebCoreMockSCWindow> _window;
    RefPtr<WebCore::MockRealtimeVideoSource> _mockSource;
    CGSize _mockContentSize;
    float _mockContentScale;
    BOOL _isTab;
}
- (instancetype)initWithWindow:(WebCoreMockSCWindow *)window source:(Ref<WebCore::MockRealtimeVideoSource>&&)source contentSize:(CGSize)contentSize contentScale:(float)contentScale isTab:(BOOL)isTab;
- (SCShareableContentStyle)style;
- (NSArray *)includedWindows;
- (NSArray *)includedDisplays;
- (CGRect)contentRect;
- (float)pointPixelScale;
- (WebCore::MockRealtimeVideoSource&)mockSource;
- (CGSize)mockContentSize;
- (void)setMockContentSize:(CGSize)contentSize;
- (float)mockContentScale;
@end

@implementation WebCoreMockSCContentFilter
- (instancetype)initWithWindow:(WebCoreMockSCWindow *)window source:(Ref<WebCore::MockRealtimeVideoSource>&&)source contentSize:(CGSize)contentSize contentScale:(float)contentScale isTab:(BOOL)isTab
{
    self = [super init];
    if (!self)
        return self;

    _window = window;
    _mockSource = WTF::move(source);
    _mockContentSize = contentSize;
    _mockContentScale = contentScale;
    _isTab = isTab;
    return self;
}

- (SCShareableContentStyle)style
{
    return SCShareableContentStyleWindow;
}

- (NSArray *)includedWindows
{
    return @[ _window ];
}

- (NSArray *)includedDisplays
{
    return @[ ];
}

- (CGRect)contentRect
{
    // We mimick SCK for the offscreen tab capture window.
    // The actual content size and pixel scale are only known from the attachments of the video frames.
    if (_isTab)
        return CGRectZero;
    return CGRectMake(0, 0, _mockContentSize.width, _mockContentSize.height);
}

- (float)pointPixelScale
{
    if (_isTab)
        return 1;
    return _mockContentScale;
}

- (WebCore::MockRealtimeVideoSource&)mockSource
{
    return *_mockSource;
}

- (CGSize)mockContentSize
{
    return _mockContentSize;
}

- (void)setMockContentSize:(CGSize)contentSize
{
    _mockContentSize = contentSize;
}

- (float)mockContentScale
{
    return _mockContentScale;
}
@end

static WeakObjCPtr<WebCoreMockSCContentFilter>& latestCaptureContentFilter()
{
    ASSERT(isMainThread());
    static NeverDestroyed<WeakObjCPtr<WebCoreMockSCContentFilter>> filter;
    return filter.get();
}

@interface WebCoreMockSCStream : NSObject {
    RetainPtr<WebCoreMockSCContentFilter> _filter;
    RetainPtr<SCStreamConfiguration> _configuration;
    RetainPtr<id<SCStreamOutput>> _output;
    OSObjectPtr<dispatch_queue_t> _sampleHandlerQueue;
    RefPtr<WebCore::ImageBuffer> _frameBuffer;
    std::unique_ptr<WebCore::ImageTransferSessionVT> _transferSession;
    std::unique_ptr<RunLoop::Timer> _timer;
}
- (instancetype)initWithFilter:(WebCoreMockSCContentFilter *)filter configuration:(SCStreamConfiguration *)configuration;
- (BOOL)addStreamOutput:(id<SCStreamOutput>)output type:(SCStreamOutputType)type sampleHandlerQueue:(dispatch_queue_t)sampleHandlerQueue error:(NSError **)error;
- (void)startCaptureWithCompletionHandler:(void (^)(NSError *))completionHandler;
- (void)stopCaptureWithCompletionHandler:(void (^)(NSError *))completionHandler;
- (void)updateConfiguration:(SCStreamConfiguration *)configuration completionHandler:(void (^)(NSError *))completionHandler;
- (void)updateContentFilter:(SCContentFilter *)contentFilter completionHandler:(void (^)(NSError *))completionHandler;
@end

@implementation WebCoreMockSCStream
- (instancetype)initWithFilter:(WebCoreMockSCContentFilter *)filter configuration:(SCStreamConfiguration *)configuration
{
    self = [super init];
    if (!self)
        return self;

    _filter = filter;
    _configuration = configuration;
    latestCaptureContentFilter() = filter;
    return self;
}

- (BOOL)addStreamOutput:(id<SCStreamOutput>)output type:(SCStreamOutputType)type sampleHandlerQueue:(dispatch_queue_t)sampleHandlerQueue error:(NSError **)error
{
    ASSERT_UNUSED(type, type == SCStreamOutputTypeScreen);
    UNUSED_PARAM(error);

    _output = output;
    _sampleHandlerQueue = sampleHandlerQueue;
    return YES;
}

- (void)startCaptureWithCompletionHandler:(void (^)(NSError *))completionHandler
{
    if (!_timer) {
        _timer = makeUnique<RunLoop::Timer>(RunLoop::mainSingleton(), "WebCoreMockSCStream Timer"_s, [weakSelf = WeakObjCPtr<WebCoreMockSCStream> { self }] {
            if (RetainPtr strongSelf = weakSelf.get())
                [strongSelf produceFrame];
        });
    }

    protect([_filter mockSource])->start();
    [self callCompletionHandler:completionHandler];
    _timer->startRepeating([self frameInterval]);
}

- (void)stopCaptureWithCompletionHandler:(void (^)(NSError *))completionHandler
{
    if (_timer)
        _timer->stop();
    protect([_filter mockSource])->stop();
    [self callCompletionHandler:completionHandler];
}

- (void)updateConfiguration:(SCStreamConfiguration *)configuration completionHandler:(void (^)(NSError *))completionHandler
{
    _configuration = configuration;
    if (_timer && _timer->isActive())
        _timer->startRepeating([self frameInterval]);
    [self callCompletionHandler:completionHandler];
}

- (void)updateContentFilter:(SCContentFilter *)contentFilter completionHandler:(void (^)(NSError *))completionHandler
{
    RetainPtr filter = dynamic_objc_cast<WebCoreMockSCContentFilter>(contentFilter);
    ASSERT(filter);
    if (filter) {
        if (_timer && _timer->isActive()) {
            protect([_filter mockSource])->stop();
            protect([filter mockSource])->start();
        }
        _filter = WTF::move(filter);
        latestCaptureContentFilter() = _filter.get();
    }
    [self callCompletionHandler:completionHandler];
}

- (void)callCompletionHandler:(void (^)(NSError *))completionHandler
{
    // Like ScreenCaptureKit, we call completion handlers asynchronously, off the main thread.
    // We use the sample handler queue when available to ensure that the start completion handler is called before the first frame is sent.
    auto block = makeBlockPtr([completionHandler = makeBlockPtr(completionHandler)] {
        completionHandler(nil);
    });
    if (_sampleHandlerQueue)
        dispatch_async(_sampleHandlerQueue, block.get());
    else
        dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_DEFAULT, 0), block.get());
}

- (Seconds)frameInterval
{
    CMTime minimumFrameInterval = [_configuration minimumFrameInterval];
    if (CMTIME_IS_NUMERIC(minimumFrameInterval) && minimumFrameInterval.value > 0)
        return Seconds { PAL::CMTimeGetSeconds(minimumFrameInterval) };
    return 1_s / 30;
}

- (void)produceFrame
{
    if (!_output)
        return;

    auto contentSize = [_filter mockContentSize];
    auto scale = [_filter mockContentScale];
    WebCore::FloatSize nativeSize { static_cast<float>(contentSize.width * scale), static_cast<float>(contentSize.height * scale) };
    if (nativeSize.isEmpty())
        return;

    WebCore::IntSize frameSize {
        [_configuration width] ? static_cast<int>([_configuration width]) : 1920,
        [_configuration height] ? static_cast<int>([_configuration height]) : 1080
    };
    float contentScale = std::min({ 1.f, frameSize.width() / nativeSize.width(), frameSize.height() / nativeSize.height() });

    if (!_frameBuffer || _frameBuffer->truncatedLogicalSize() != frameSize)
        _frameBuffer = WebCore::ImageBuffer::create(frameSize, WebCore::RenderingMode::Unaccelerated, WebCore::RenderingPurpose::Unspecified, 1, WebCore::ColorSpace::SRGB(), WebCore::PixelFormat::BGRA8);

    RefPtr frameBuffer = _frameBuffer;
    RefPtr sourceBuffer = protect([_filter mockSource])->imageBuffer();
    if (!sourceBuffer || !frameBuffer)
        return;

    frameBuffer->context().fillRect({ { }, frameSize }, WebCore::Color::black);
    frameBuffer->context().drawImageBuffer(*sourceBuffer, WebCore::FloatRect { { }, nativeSize * contentScale });

    RefPtr frameImage = frameBuffer->copyNativeImage();
    if (!frameImage)
        return;

    OSType pixelFormat = [_configuration pixelFormat];
    if (!_transferSession || _transferSession->pixelFormat() != pixelFormat)
        _transferSession = WebCore::ImageTransferSessionVT::create(pixelFormat);

    auto presentationTime = MonotonicTime::now().secondsSinceEpoch().seconds();
    RefPtr videoFrame = _transferSession->createVideoFrame(frameImage->platformImage(), MediaTime::createWithDouble(presentationTime), frameSize);
    if (!videoFrame)
        return;

    RetainPtr sampleBuffer = WebCore::createVideoSampleBuffer(videoFrame->pixelBuffer(), PAL::CMTimeMakeWithSeconds(presentationTime, 1000000));
    if (!sampleBuffer)
        return;

    RetainPtr attachmentsArray = PAL::CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, true);
    if (!attachmentsArray || !CFArrayGetCount(attachmentsArray))
        return;

    // The content rect is in points, at the origin of the frame.
    RetainPtr contentRect = bridge_cast(adoptCF(CGRectCreateDictionaryRepresentation(CGRectMake(0, 0, contentSize.width * contentScale, contentSize.height * contentScale))));
    RetainPtr attachments = (__bridge NSMutableDictionary *)CFArrayGetValueAtIndex(attachmentsArray, 0);
    [attachments setObject:@(SCFrameStatusComplete) forKey:SCStreamFrameInfoStatus];
    [attachments setObject:contentRect forKey:SCStreamFrameInfoContentRect];
    [attachments setObject:@(scale) forKey:SCStreamFrameInfoScaleFactor];
    [attachments setObject:@(contentScale) forKey:SCStreamFrameInfoContentScale];

    dispatch_async(_sampleHandlerQueue, makeBlockPtr([protectedSelf = RetainPtr { self }, output = _output, sampleBuffer = WTF::move(sampleBuffer)] mutable {
        [output stream:(SCStream *)protectedSelf.get() didOutputSampleBuffer:sampleBuffer ofType:SCStreamOutputTypeScreen];
        callOnMainRunLoop([protectedSelf = WTF::move(protectedSelf)] { });
    }).get());
}
@end

namespace WebCore {

RetainPtr<SCContentFilter> createMockSCContentFilter(uint32_t windowID, const CaptureDevice& device)
{
    // The default size of mock tab devices is in pixels, the mock content is at 2x.
    constexpr float mockContentScale = 2;

    IntSize size { 1280, 720 };
    if (auto mockDevice = MockRealtimeMediaSourceCenter::mockDeviceWithPersistentID(device.persistentId()); mockDevice && mockDevice->isDisplay())
        size = std::get<MockDisplayProperties>(mockDevice->properties).defaultSize;

    auto contentSize = CGSizeMake(size.width() / mockContentScale, size.height() / mockContentScale);
    RetainPtr window = adoptNS([[WebCoreMockSCWindow alloc] initWithWindowID:windowID title:device.label().createNSString() frame:CGRectMake(0, 0, contentSize.width, contentSize.height)]);
    Ref source = MockRealtimeVideoSourceMac::createForMockDisplayCapturer(String { device.persistentId() }, AtomString { device.label() }, MediaDeviceHashSalts { "persistent"_s, "ephemeral"_s }, std::nullopt);
    RetainPtr filter = adoptNS([[WebCoreMockSCContentFilter alloc] initWithWindow:window source:WTF::move(source) contentSize:contentSize contentScale:mockContentScale isTab:device.type() == CaptureDevice::DeviceType::BrowserTab]);

    return (SCContentFilter *)filter.get();
}

RetainPtr<SCStream> createMockSCStream(SCContentFilter* contentFilter, SCStreamConfiguration* configuration)
{
    RetainPtr mockFilter = dynamic_objc_cast<WebCoreMockSCContentFilter>(contentFilter);
    if (!mockFilter)
        return nullptr;

    return (SCStream *)adoptNS([[WebCoreMockSCStream alloc] initWithFilter:mockFilter configuration:configuration]).get();
}

void resizeLatestMockSCContent()
{
    RetainPtr filter = latestCaptureContentFilter().get();
    if (!filter)
        return;

    auto contentSize = [filter mockContentSize];
    [filter setMockContentSize:CGSizeMake(contentSize.width * 1.5, contentSize.height * 1.5)];
}

} // namespace WebCore

#endif // HAVE(SCREEN_CAPTURE_KIT) && HAVE(WINDOW_CAPTURE)
