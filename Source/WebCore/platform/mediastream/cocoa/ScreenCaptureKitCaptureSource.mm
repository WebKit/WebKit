/*
 * Copyright (C) 2021-2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#import "config.h"
#import "ScreenCaptureKitCaptureSource.h"

#if HAVE(SCREEN_CAPTURE_KIT)

#import "DisplayCaptureManager.h"
#import "ImageTransferSessionVT.h"
#import "Logging.h"
#import "PlatformMediaSessionManager.h"
#import "PlatformScreen.h"
#import "RealtimeMediaSourceCenter.h"
#import "RealtimeVideoUtilities.h"
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <pal/spi/cg/CoreGraphicsSPI.h>
#import <wtf/BlockObjCExceptions.h>
#import <wtf/BlockPtr.h>
#import <wtf/NeverDestroyed.h>
#import <wtf/TZoneMallocInlines.h>
#import <wtf/cf/TypeCastsCF.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/StringToIntegerConversion.h>

#import <pal/cf/CoreMediaSoftLink.h>
#import <pal/mac/ScreenCaptureKitSoftLink.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunguarded-availability-new"

using namespace WebCore;
@interface WebCoreScreenCaptureKitHelper : NSObject<SCStreamDelegate, SCStreamOutput> {
    WeakPtr<ScreenCaptureKitCaptureSource> _callback;
}

- (instancetype)initWithCallback:(WeakPtr<ScreenCaptureKitCaptureSource>&&)callback;
- (void)disconnect;
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error;
- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer ofType:(SCStreamOutputType)type;
- (void)outputVideoEffectDidStartForStream:(SCStream *)stream;
- (void)outputVideoEffectDidStopForStream:(SCStream *)stream;
@end

@implementation WebCoreScreenCaptureKitHelper
- (instancetype)initWithCallback:(WeakPtr<ScreenCaptureKitCaptureSource>&&)callback
{
    self = [super init];
    if (!self)
        return self;

    _callback = WTF::move(callback);
    return self;
}

- (void)disconnect
{
    _callback = nullptr;
}

- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error
{
    callOnMainRunLoop([strongSelf = RetainPtr { self }, error = RetainPtr { error }]() mutable {
        if (RefPtr callback = strongSelf->_callback.get())
            callback->sessionFailedWithError(WTF::move(error), "-[SCStreamDelegate stream:didStopWithError:] called"_s);
    });
}

- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer ofType:(SCStreamOutputType)type
{
    ASSERT(type == SCStreamOutputTypeScreen);

    if (!sampleBuffer) {
        RELEASE_LOG_ERROR(WebRTC, "stream:didOutputSampleBuffer:ofType: - NULL sample buffer!");
        return;
    }

    callOnMainRunLoop([strongSelf = RetainPtr { self }, sampleBuffer = RetainPtr { sampleBuffer }]() mutable {
        if (RefPtr callback = strongSelf->_callback.get())
            callback->streamDidOutputVideoSampleBuffer(WTF::move(sampleBuffer));
    });
}

- (void)outputVideoEffectDidStartForStream:(SCStream *)stream
{
    callOnMainRunLoop([strongSelf = RetainPtr { self }]() mutable {
        if (RefPtr callback = strongSelf->_callback.get())
            callback->outputVideoEffectDidStartForStream();
    });
}

- (void)outputVideoEffectDidStopForStream:(SCStream *)stream
{
    callOnMainRunLoop([strongSelf = RetainPtr { self }]() mutable {
        if (RefPtr callback = strongSelf->_callback.get())
            callback->outputVideoEffectDidStopForStream();
    });
}

@end

#pragma clang diagnostic pop

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(ScreenCaptureKitCaptureSource);

ALLOW_NEW_API_WITHOUT_GUARDS_BEGIN

constexpr IntSize defaultIntrinsicSize = { 640, 480 };

static float pointPixelScale(SCContentFilter *contentFilter)
{
    auto scale = [contentFilter pointPixelScale];
    return scale ? scale : 1;
}

static std::optional<FloatSize> contentSizeFromFilter(SCContentFilter *contentFilter)
{
    FloatSize contentSize { [contentFilter contentRect].size };
    if (contentSize.isEmpty())
        return { };
    return contentSize.scaled(pointPixelScale(contentFilter));
}

bool ScreenCaptureKitCaptureSource::isAvailable()
{
    return PAL::isScreenCaptureKitFrameworkAvailable();
}

ScreenCaptureKitCaptureSource::ScreenCaptureKitCaptureSource(CapturerObserver& observer, const CaptureDevice& device, UniqueRef<ScreenCaptureKitSelection>&& selection)
    : DisplayCaptureSourceCocoa::Capturer(observer)
    , m_contentSelection(WTF::move(selection))
    , m_captureDevice(device)
{
    RetainPtr contentFilter = m_contentSelection->contentFilter();
    auto contentSize = contentSizeFromFilter(contentFilter);
    m_isContentSizeKnown = contentSize && m_captureDevice.type() != CaptureDevice::DeviceType::BrowserTab;
    m_contentSize = contentSize.value_or(FloatSize { defaultIntrinsicSize }.scaled(pointPixelScale(contentFilter)));
}

ScreenCaptureKitCaptureSource::~ScreenCaptureKitCaptureSource()
{
    if (!m_sessionSource)
        ScreenCaptureKitSharingSessionManager::singleton().captureSourceWasDestroyedWithoutSession();

    if (auto callback = std::exchange(m_whenReadyCallback, { })) {
        callOnMainRunLoop([callback = WTF::move(callback)]() mutable {
            callback({ "Source no longer needed"_s , MediaAccessDenialReason::InvalidAccess });
        });
    }
}

void ScreenCaptureKitCaptureSource::whenReady(CompletionHandler<void(CaptureSourceError&&)>&& callback)
{
    if (m_didReceiveVideoFrame) {
        callback({ });
        return;
    }

    m_whenReadyCallback = WTF::move(callback);

    if (m_isRunning)
        return;

    m_isPrewarming = true;
    // We start to get the first frame. The frame size allows to finalize initialization of the source settings.
    startInternal(IsPrewarming::Yes);
}

bool ScreenCaptureKitCaptureSource::start()
{
    startInternal(IsPrewarming::No);
    m_contentSelection->setMuted(!m_isRunning);
    return m_isRunning;
}

void ScreenCaptureKitCaptureSource::startInternal(IsPrewarming isPrewarming)
{
    ASSERT(isAvailable());
    ASSERT(!m_whenReadyCallback || !m_isRunning);

    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);

    m_isPrewarming = isPrewarming == IsPrewarming::Yes;

    if (m_isRunning)
        return;

    m_isRunning = true;
    startContentStream();
}

void ScreenCaptureKitCaptureSource::stop()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);

    m_isRunning = false;
    m_contentSelection->setMuted(true);
    if (!contentStream())
        return;

    auto stopHandler = makeBlockPtr([weakThis = WeakPtr { *this }] (NSError *error) mutable {
        callOnMainRunLoop([weakThis = WTF::move(weakThis), error = RetainPtr { error }]() mutable {
            if (!error)
                return;

            if (RefPtr protectedThis = weakThis.get())
                protectedThis->sessionFailedWithError(WTF::move(error), "-[SCStream stopCaptureWithCompletionHandler:] failed"_s);
        });
    });
    [protect(contentStream()) stopCaptureWithCompletionHandler:stopHandler.get()];

    // We do not nullify m_sessionSource to keep the picker active since it is helping capture for some fullscreen cases.
    if (m_sessionSource)
        m_contentSelection->setFilter(m_sessionSource->contentFilter());
}

void ScreenCaptureKitCaptureSource::end()
{
    stop();
    m_contentSelection->end();
}

void ScreenCaptureKitCaptureSource::sessionFailedWithError(RetainPtr<NSError>&& error, const String& message)
{
    RELEASE_ASSERT(isMainThread());

    if (!m_isRunning)
        return;

    ERROR_LOG_IF(loggerPtr() && error, LOGIDENTIFIER, message, " with error '", error.get(), "'");
    ERROR_LOG_IF(loggerPtr() && !error, LOGIDENTIFIER, message);

    captureFailed();
    m_sessionSource = nullptr;
}

void ScreenCaptureKitCaptureSource::sessionFilterDidChange(SCContentFilter* contentFilter)
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);

#if HAVE(WINDOW_CAPTURE)
    ASSERT(isMainThread());

    std::optional<CaptureDevice> device;
    switch ([contentFilter style]) {
    case SCShareableContentStyleWindow: {
        RetainPtr windows = retainPtr(contentFilter.includedWindows);
        ASSERT([windows count] == 1);
        if (![windows count])
            return;

        RetainPtr window = retainPtr(windows.get()[0]);
        device = CaptureDevice(String::number([window windowID]), CaptureDevice::DeviceType::Window, [window title], emptyString(), true);
        break;
    }
    case SCShareableContentStyleDisplay: {
        RetainPtr displays = retainPtr(contentFilter.includedDisplays);
        ASSERT([displays count] == 1);
        if (![displays count])
            return;

        RetainPtr display = retainPtr(displays.get()[0]);
        device = CaptureDevice(String::number([display displayID]), CaptureDevice::DeviceType::Screen, "Screen"_str, emptyString(), true);
        break;
    }
    case SCShareableContentStyleNone:
    case SCShareableContentStyleApplication:
    default:
        ASSERT_NOT_REACHED();
        return;
    }
    if (!device) {
        sessionFailedWithError(nil, "Unknown CaptureDevice after content changed"_s);
        return;
    }

    m_captureDevice = device.value();

    bool didContentSizeChange = false;
    if (auto contentSize = contentSizeFromFilter(contentFilter); contentSize && *contentSize != m_contentSize) {
        m_contentSize = *contentSize;
        ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, "resetting m_contentSize to ", m_contentSize);
        m_streamConfiguration = nullptr;
        didContentSizeChange = true;
    }

    if (contentStream()) {
        auto completionHandler = makeBlockPtr([weakThis = WeakPtr { *this }] (NSError *error) mutable {
            if (!error)
                return;

            callOnMainRunLoop([weakThis = WTF::move(weakThis), error = RetainPtr { error }]() mutable {
                if (RefPtr protectedThis = weakThis.get())
                    protectedThis->sessionFailedWithError(WTF::move(error), "-[SCStream updateContentFilter:completionHandler:] failed"_s);
            });
        });

        [protect(contentStream()) updateContentFilter:contentFilter completionHandler:completionHandler.get()];
        if (didContentSizeChange)
            updateStreamConfiguration();
    }

    configurationChanged();
#else
    UNUSED_PARAM(contentFilter);
#endif
}

void ScreenCaptureKitCaptureSource::sessionStreamDidEnd(SCStream* stream)
{
    ASSERT_UNUSED(stream, stream == contentStream());
    sessionFailedWithError(nil, "sessionDidEnd"_s);
}

DisplayCaptureSourceCocoa::DisplayFrameType ScreenCaptureKitCaptureSource::generateFrame()
{
    return m_currentFrame;
}

RetainPtr<SCStreamConfiguration> ScreenCaptureKitCaptureSource::streamConfiguration()
{
    if (m_streamConfiguration)
        return m_streamConfiguration;

    m_streamConfiguration = adoptNS([PAL::allocSCStreamConfigurationInstance() init]);
    [m_streamConfiguration setPixelFormat:preferedPixelBufferFormat()];
    [m_streamConfiguration setShowsCursor:YES];

#if HAVE(WINDOW_CAPTURE)
    [m_streamConfiguration setQueueDepth:6];
    [m_streamConfiguration setColorSpaceName:kCGColorSpaceSRGB];
    [m_streamConfiguration setColorMatrix:kCGDisplayStreamYCbCrMatrix_SMPTE_240M_1995];
    [m_streamConfiguration setPresenterOverlayPrivacyAlertSetting:SCPresenterOverlayAlertSettingNever];
#endif

    if (m_frameRate)
        [m_streamConfiguration setMinimumFrameInterval:PAL::CMTimeMakeWithSeconds(1 / m_frameRate, 1000)];

    if (auto frameSize = roundedIntSize(m_contentSize); !frameSize.isEmpty()) {
        [m_streamConfiguration setWidth:frameSize.width()];
        [m_streamConfiguration setHeight:frameSize.height()];
    }

    return m_streamConfiguration;
}

void ScreenCaptureKitCaptureSource::startContentStream()
{
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);

    if (!m_captureHelper)
        lazyInitialize(m_captureHelper, adoptNS([[WebCoreScreenCaptureKitHelper alloc] initWithCallback:this]));

    RetainPtr selectionContentFilter = m_contentSelection->contentFilter();
    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, "content size = ", m_contentSize, ", contentFilter.contentRect = ", FloatRect { [selectionContentFilter contentRect] }, ", contentFilter.pointPixelScale = ", [selectionContentFilter pointPixelScale]);

    if (!selectionContentFilter) {
        sessionFailedWithError(nil, "Unknown display device - no content filter"_s);
        return;
    }

    m_sessionSource = ScreenCaptureKitSharingSessionManager::singleton().createSessionSourceForDevice(*this, selectionContentFilter, streamConfiguration(), (SCStreamDelegate*)m_captureHelper.get());
    if (!m_sessionSource) {
        sessionFailedWithError(nil, "Failed to allocate stream"_s);
        return;
    }

    RetainPtr contentStream = this->contentStream();
    NSError *error = nil;
    if (![contentStream addStreamOutput:m_captureHelper.get() type:SCStreamOutputTypeScreen sampleHandlerQueue:protect(captureQueue()) error:&error]) {
        sessionFailedWithError(WTF::move(error), "-[SCStream addStreamOutput:type:sampleHandlerQueue:error:] failed"_s);
        return;
    }

    auto completionHandler = makeBlockPtr([weakThis = WeakPtr { *this }, identifier = LOGIDENTIFIER] (NSError *error) mutable {
        callOnMainRunLoop([weakThis = WTF::move(weakThis), error = RetainPtr { error }, identifier]() mutable {
            RefPtr protectedThis = weakThis.get();
            if (!protectedThis)
                return;

            if (error) {
                protectedThis->sessionFailedWithError(WTF::move(error), "-[SCStream startCaptureWithCompletionHandler:] failed"_s);
                return;
            }

            ALWAYS_LOG_WITH_THIS_IF_POSSIBLE(protectedThis, identifier, "stream started");
        });
    });

    [contentStream startCaptureWithCompletionHandler:completionHandler.get()];

    m_isRunning = true;
}

IntSize ScreenCaptureKitCaptureSource::intrinsicSize() const
{
    // The content size comes from the content filter until we get the first video frame, whose attachments give the actual content size.
    return roundedIntSize(m_contentSize);
}

void ScreenCaptureKitCaptureSource::updateStreamConfiguration()
{
    ASSERT(contentStream());

    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER);

    auto completionHandler = makeBlockPtr([weakThis = WeakPtr { *this }] (NSError *error) mutable {
        if (!error)
            return;

        callOnMainRunLoop([weakThis = WTF::move(weakThis), error = RetainPtr { error }]() mutable {
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->sessionFailedWithError(WTF::move(error), "-[SCStream updateConfiguration:completionHandler:] failed"_s);
        });
    });

    [protect(contentStream()) updateConfiguration:streamConfiguration().get() completionHandler:completionHandler.get()];
}

void ScreenCaptureKitCaptureSource::commitConfiguration(const RealtimeMediaSourceSettings& settings)
{
    if (m_frameRate == settings.frameRate())
        return;

    m_frameRate = settings.frameRate();

    ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, m_frameRate);

    if (!contentStream())
        return;

    m_streamConfiguration = nullptr;
    updateStreamConfiguration();
}

void ScreenCaptureKitCaptureSource::streamDidOutputVideoSampleBuffer(RetainPtr<CMSampleBufferRef> sampleBuffer)
{
    RELEASE_ASSERT(isMainThread());
    ASSERT(sampleBuffer);

    if (m_didReceiveVideoFrame && m_isPrewarming) {
        ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, "pre-warming, ignoring frame");
        return;
    }

    RetainPtr attachments = (__bridge NSArray *)PAL::CMSampleBufferGetSampleAttachmentsArray(sampleBuffer.get(), false);
    std::optional<SCFrameStatus> status;
    double contentScale = 1;
    double scaleFactor = 1;
    FloatRect contentRect;
    bool shouldDisallowReconfiguration = false;
    [attachments.get() enumerateObjectsUsingBlock:makeBlockPtr([weakThis = WeakPtr { *this }, &scaleFactor, &contentScale, &contentRect, &shouldDisallowReconfiguration, &status] (NSDictionary *attachment, NSUInteger, BOOL*) {

        RefPtr protectedThis = weakThis.get();
        if (!protectedThis)
            return;

        if (RetainPtr scaleFactorNumber = dynamic_objc_cast<NSNumber>(attachment[SCStreamFrameInfoScaleFactor]))
            scaleFactor = [scaleFactorNumber floatValue];

        if (RetainPtr contentScaleNumber = dynamic_objc_cast<NSNumber>(attachment[SCStreamFrameInfoContentScale]))
            contentScale = [contentScaleNumber floatValue];

        if (RetainPtr contentRectDictionary = dynamic_cf_cast<CFDictionaryRef>(attachment[SCStreamFrameInfoContentRect])) {
            CGRect cgRect;
            if (CGRectMakeWithDictionaryRepresentation(contentRectDictionary.get(), &cgRect))
                contentRect = cgRect;
        }

#if HAVE(WINDOW_CAPTURE)
        if (protectedThis->m_isVideoEffectEnabled) {
            if (RetainPtr overlayRectDictionary = dynamic_cf_cast<CFDictionaryRef>(attachment[SCStreamFrameInfoPresenterOverlayContentRect])) {
                CGRect overlayRect;
                if (CGRectMakeWithDictionaryRepresentation(overlayRectDictionary.get(), &overlayRect))
                    shouldDisallowReconfiguration = overlayRect.origin.x && overlayRect.origin.y;
            }
        }

        if (!status) {
            RetainPtr statusNumber = dynamic_objc_cast<NSNumber>(attachment[SCStreamFrameInfoStatus]);
            if (!statusNumber)
                return;

            status = (SCFrameStatus)[statusNumber integerValue];
        }
#else
        UNUSED_PARAM(status);
        UNUSED_PARAM(shouldDisallowReconfiguration);
#endif
    }).get()];

    if (status) {
        switch (*status) {
        case SCFrameStatusStarted:
        case SCFrameStatusComplete:
            break;
        case SCFrameStatusIdle:
        case SCFrameStatusBlank:
        case SCFrameStatusSuspended:
        case SCFrameStatusStopped:
            return;
        }
    }

    if (scaleFactor != 1)
        contentRect.scale(scaleFactor);

    auto scaledContentRect = contentRect;
    if (contentScale && contentScale != 1)
        scaledContentRect.scale(1 / contentScale);

    auto areSizesRoughlyEqual = [] (auto sizeA, auto sizeB) {
        return std::fabs(sizeA.width() - sizeB.width()) < 2 && std::abs(sizeA.height() - sizeB.height()) < 2;
    };

    if (!m_isContentSizeKnown) {
        m_isContentSizeKnown = true;
        if (!scaledContentRect.isEmpty() && !areSizesRoughlyEqual(m_contentSize, scaledContentRect.size())) {
            m_contentSize = scaledContentRect.size();
            ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, "Discarding frame and setting m_contentSize to ", m_contentSize);
            m_streamConfiguration = nullptr;
            updateStreamConfiguration();
            return;
        }
    }

    m_currentFrame = WTF::move(sampleBuffer);

    // FIXME: for now we will rely on cropping to handle large presenter overlay.
    // We might further want to reduce calling updateStreamConfiguration once we crop when user is resizing.
    bool didContentSizeChange = false;
    if (!shouldDisallowReconfiguration && !scaledContentRect.isEmpty() && !areSizesRoughlyEqual(m_contentSize, scaledContentRect.size())) {
        m_contentSize = scaledContentRect.size();
        ALWAYS_LOG_IF_POSSIBLE(LOGIDENTIFIER, "resetting m_contentSize to ", m_contentSize);
        m_streamConfiguration = nullptr;
        updateStreamConfiguration();
        didContentSizeChange = true;
    }

    auto frameSize = FloatSize(PAL::CMVideoFormatDescriptionGetPresentationDimensions(protect(PAL::CMSampleBufferGetFormatDescription(m_currentFrame)), true, true));

    if (!contentRect.size().isEmpty() && !frameSize.isEmpty() && !areSizesRoughlyEqual(contentRect.size(), frameSize)) {
        if (!m_transferSession)
            lazyInitialize(m_transferSession, ImageTransferSessionVT::create(preferedPixelBufferFormat()));

        m_transferSession->setCroppingRectangle(contentRect, frameSize);
        if (auto newFrame = m_transferSession->convertCMSampleBuffer(m_currentFrame, IntSize { contentRect.size() }))
            m_currentFrame = WTF::move(newFrame);
    }

    if (didContentSizeChange || !m_didReceiveVideoFrame)
        configurationChanged();

    if (!m_didReceiveVideoFrame) {
        m_didReceiveVideoFrame = true;
        if (m_whenReadyCallback)
            m_whenReadyCallback({ });
    }
}

dispatch_queue_t ScreenCaptureKitCaptureSource::captureQueue()
{
    if (!m_captureQueue)
        m_captureQueue = adoptOSObject(dispatch_queue_create("CGDisplayStreamCaptureSource Capture Queue", serialQueueWithAutoreleasePoolAttrSingleton()));

    return m_captureQueue.get();
}

CaptureDevice::DeviceType ScreenCaptureKitCaptureSource::deviceType() const
{
    return m_captureDevice.type();
}

std::optional<CaptureDevice> ScreenCaptureKitCaptureSource::screenCaptureDeviceWithPersistentID(const String& displayIDString)
{
    if (!isAvailable()) {
        RELEASE_LOG_ERROR(WebRTC, "ScreenCaptureKitCaptureSource::screenCaptureDeviceWithPersistentID: screen capture unavailable");
        return std::nullopt;
    }

    auto displayID = parseInteger<uint32_t>(displayIDString);
    if (!displayID) {
        RELEASE_LOG_ERROR(WebRTC, "ScreenCaptureKitCaptureSource::screenCaptureDeviceWithPersistentID: invalid display ID");
        return std::nullopt;
    }

    return CaptureDevice(String::number(displayID.value()), CaptureDevice::DeviceType::Screen, "ScreenCaptureDevice"_s, emptyString(), true);
}

std::optional<CaptureDevice> ScreenCaptureKitCaptureSource::windowCaptureDeviceWithPersistentID(const String& windowIDString)
{
    auto windowID = parseInteger<uint32_t>(windowIDString);
    if (!windowID) {
        RELEASE_LOG_ERROR(WebRTC, "ScreenCaptureKitCaptureSource::windowCaptureDeviceWithPersistentID: invalid window ID");
        return std::nullopt;
    }

    return CaptureDevice(String::number(windowID.value()), CaptureDevice::DeviceType::Window, emptyString(), emptyString(), true);
}

ALLOW_NEW_API_WITHOUT_GUARDS_END

} // namespace WebCore

#endif // HAVE(SCREEN_CAPTURE_KIT)
