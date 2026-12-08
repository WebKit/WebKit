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

#if ENABLE(WRITING_TOOLS)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import <CoreGraphics/CoreGraphics.h>
#import <WebKit/WKWebView.h>
#import <WebKit/_WKTextPreview.h>
#import <dlfcn.h>
#import <functional>
#import <memory>
#import <optional>
#import <wtf/BlockPtr.h>
#import <wtf/FileSystem.h>
#import <wtf/RetainPtr.h>
#import <wtf/Vector.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/posix/POSIXExtras.h>
#import <wtf/text/CString.h>
#import <wtf/text/WTFString.h>

#if PLATFORM(IOS_FAMILY)
#import <UIKit/UIKit.h>
#else
#import <AppKit/AppKit.h>
#endif

@protocol TestWKIntelligenceTextEffectCoordinatorDelegate;

@protocol TestWKIntelligenceTextEffectCoordinating <NSObject>

@property (nonatomic, readonly) BOOL hasActiveEffects;

- (instancetype)initWithDelegate:(id<TestWKIntelligenceTextEffectCoordinatorDelegate>)delegate;
- (void)startAnimationForRange:(NSRange)range completion:(void (^)(void))completion;
- (void)requestReplacementWithProcessedRange:(NSRange)range finished:(BOOL)finished characterDelta:(NSInteger)characterDelta operation:(void (^)(void (^)(void)))operation completion:(void (^)(void))completion;
- (void)flushReplacementsWithCompletionHandler:(void (^)(void))completionHandler;
- (void)restoreSelectionAcceptedReplacements:(BOOL)acceptedReplacements completionHandler:(void (^)(void))completionHandler;
- (void)hideEffectsWithCompletionHandler:(void (^)(void))completionHandler;
- (void)showEffectsWithCompletionHandler:(void (^)(void))completionHandler;

@end

@protocol TestWKIntelligenceTextEffectCoordinatorDelegate <NSObject>

#if PLATFORM(IOS_FAMILY)
- (UIView *)viewForIntelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator;
- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator textPreviewsForRange:(NSRange)range completion:(void (^)(UITargetedPreview *))completion;
#else
- (NSView *)viewForIntelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator;
- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator textPreviewsForRange:(NSRange)range completion:(void (^)(NSArray<_WKTextPreview *> *))completion;
#endif

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator contentPreviewForRange:(NSRange)range completion:(void (^)(_WKTextPreview *))completion;
- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator rectsForProofreadingSuggestionsInRange:(NSRange)range completion:(void (^)(NSArray<NSValue *> *))completion;
- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator updateTextVisibilityForRange:(NSRange)range visible:(BOOL)visible identifier:(NSUUID *)identifier completion:(void (^)(void))completion;
- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator decorateReplacementsForRange:(NSRange)range completion:(void (^)(void))completion;
- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator setSelectionForRange:(NSRange)range completion:(void (^)(void))completion;

@end

static Class loadIntelligenceTextEffectCoordinatorClass(NSString *className)
{
    if (Class cls = NSClassFromString(className))
        return cls;

    static void *library = [] -> void * {
        if (void *handle = dlopen("libWebKitSwift.dylib", RTLD_NOW))
            return handle;

        Dl_info info { };
        if (dladdr((const void *)[WKWebView class], &info) && info.dli_fname && *info.dli_fname) {
            auto frameworkDir = FileSystem::parentPath(String::fromUTF8(info.dli_fname));
            auto dylibPath = FileSystem::pathByAppendingComponent(frameworkDir, "Frameworks/libWebKitSwift.dylib"_s);
            if (void *handle = posixDlopen(makeUTF8CString(dylibPath), RTLD_NOW))
                return handle;
        }
        return nullptr;
    }();
    UNUSED_VARIABLE(library);
    return NSClassFromString(className);
}

static RetainPtr<CGImageRef> createIntelligenceTextEffectTestCGImage()
{
    RetainPtr colorSpace = adoptCF(CGColorSpaceCreateDeviceRGB());
    RetainPtr context = adoptCF(CGBitmapContextCreate(nullptr, 10, 10, 8, 40, colorSpace.get(), static_cast<uint32_t>(kCGImageAlphaPremultipliedLast)));
    return adoptCF(CGBitmapContextCreateImage(context.get()));
}

@interface TestIntelligenceTextEffectCoordinatorDelegate : NSObject <TestWKIntelligenceTextEffectCoordinatorDelegate> {
#if PLATFORM(IOS_FAMILY)
    RetainPtr<UIWindow> _window;
    RetainPtr<UIView> _containerView;
    RetainPtr<UIView> _contentView;
#else
    RetainPtr<NSWindow> _window;
    RetainPtr<NSView> _contentView;
#endif
    Vector<BlockPtr<void()>> _heldTextPreviews;
}

@property (nonatomic) std::function<bool(size_t, NSRange)> shouldHoldTextPreview;
@property (nonatomic) std::function<void(NSRange)> onDecorate;
@property (nonatomic, readonly) size_t textPreviewCallCount;
@property (nonatomic, readonly) size_t decorateCallCount;
@property (nonatomic, readonly) size_t heldTextPreviewCount;
@property (nonatomic, readonly) std::optional<NSRange> lastSelectedRange;

- (void)releaseAllHeldTextPreviews;

@end

@implementation TestIntelligenceTextEffectCoordinatorDelegate

- (instancetype)init
{
    self = [super init];
    if (!self)
        return nil;

    CGRect frame = CGRectMake(0, 0, 400, 200);
#if PLATFORM(IOS_FAMILY)
    _window = adoptNS([[UIWindow alloc] initWithFrame:frame]);
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if ([scene isKindOfClass:UIWindowScene.class]) {
            [_window setWindowScene:(UIWindowScene *)scene];
            break;
        }
    }
    _containerView = adoptNS([[UIView alloc] initWithFrame:frame]);
    _contentView = adoptNS([[UIView alloc] initWithFrame:frame]);
    [_containerView addSubview:_contentView.get()];
    [_window addSubview:_containerView.get()];
    [_window setHidden:NO];
#else
    _window = adoptNS([[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]);
    [_window setReleasedWhenClosed:NO];
    [_window contentView].wantsLayer = YES;
    _contentView = adoptNS([[NSView alloc] initWithFrame:frame]);
    [_contentView setWantsLayer:YES];
    [[_window contentView] addSubview:_contentView.get()];
#endif

    return self;
}

- (void)dealloc
{
    [self releaseAllHeldTextPreviews];
#if PLATFORM(IOS_FAMILY)
    [_contentView removeFromSuperview];
    [_containerView removeFromSuperview];
    [_window setHidden:YES];
#else
    [_contentView removeFromSuperview];
    [_window close];
#endif
    [super dealloc];
}

- (size_t)heldTextPreviewCount
{
    return _heldTextPreviews.size();
}

- (void)releaseAllHeldTextPreviews
{
    auto callbacks = std::exchange(_heldTextPreviews, { });
    for (auto& callback : callbacks)
        callback();
}

#if PLATFORM(IOS_FAMILY)
- (UIView *)viewForIntelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator
{
    return _contentView.get();
}

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator textPreviewsForRange:(NSRange)range completion:(void (^)(UITargetedPreview *))completion
{
    ++_textPreviewCallCount;
    RetainPtr parameters = adoptNS([[UIPreviewParameters alloc] init]);
    RetainPtr snapshotView = adoptNS([[UIView alloc] initWithFrame:CGRectMake(0, 0, 40, 20)]);
    RetainPtr target = adoptNS([[UIPreviewTarget alloc] initWithContainer:_containerView.get() center:CGPointMake(20, 10)]);
    RetainPtr preview = adoptNS([[UITargetedPreview alloc] initWithView:snapshotView.get() parameters:parameters.get() target:target.get()]);

    auto invoke = makeBlockPtr([completion = makeBlockPtr(completion), preview = WTF::move(preview)] {
        completion(preview.get());
    });

    if (_shouldHoldTextPreview && _shouldHoldTextPreview(_textPreviewCallCount, range)) {
        _heldTextPreviews.append(WTF::move(invoke));
        return;
    }

    invoke();
}
#else
- (NSView *)viewForIntelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator
{
    return _contentView.get();
}

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator textPreviewsForRange:(NSRange)range completion:(void (^)(NSArray<_WKTextPreview *> *))completion
{
    ++_textPreviewCallCount;
    RetainPtr image = createIntelligenceTextEffectTestCGImage();
    RetainPtr preview = adoptNS([[_WKTextPreview alloc] initWithSnapshotImage:image.get() presentationFrame:CGRectMake(0, 0, 40, 20)]);
    RetainPtr previews = @[ preview.get() ];

    auto invoke = makeBlockPtr([completion = makeBlockPtr(completion), previews = WTF::move(previews)] {
        completion(previews.get());
    });

    if (_shouldHoldTextPreview && _shouldHoldTextPreview(_textPreviewCallCount, range)) {
        _heldTextPreviews.append(WTF::move(invoke));
        return;
    }

    invoke();
}
#endif

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator contentPreviewForRange:(NSRange)range completion:(void (^)(_WKTextPreview *))completion
{
    RetainPtr image = range.length ? createIntelligenceTextEffectTestCGImage() : nullptr;
    RetainPtr preview = adoptNS([[_WKTextPreview alloc] initWithSnapshotImage:image.get() presentationFrame:CGRectMake(40, 0, 40, 20)]);
    completion(preview.get());
}

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator rectsForProofreadingSuggestionsInRange:(NSRange)range completion:(void (^)(NSArray<NSValue *> *))completion
{
    completion(@[ ]);
}

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator updateTextVisibilityForRange:(NSRange)range visible:(BOOL)visible identifier:(NSUUID *)identifier completion:(void (^)(void))completion
{
    completion();
}

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator decorateReplacementsForRange:(NSRange)range completion:(void (^)(void))completion
{
    ++_decorateCallCount;
    if (_onDecorate)
        _onDecorate(range);
    completion();
}

- (void)intelligenceTextEffectCoordinator:(id<TestWKIntelligenceTextEffectCoordinating>)coordinator setSelectionForRange:(NSRange)range completion:(void (^)(void))completion
{
    _lastSelectedRange = range;
    completion();
}

@end

namespace TestWebKitAPI {

TEST(IntelligenceTextEffectCoordinator, ResetDuringInFlightReplacementTextPreview)
{
    Class coordinatorClass = loadIntelligenceTextEffectCoordinatorClass(@"WKIntelligenceReplacementTextEffectCoordinator");
    ASSERT_NE(coordinatorClass, nil);

    for (BOOL finished : { YES, NO }) {
        RetainPtr delegate = adoptNS([[TestIntelligenceTextEffectCoordinatorDelegate alloc] init]);
        RetainPtr<id<TestWKIntelligenceTextEffectCoordinating>> coordinator = adoptNS([[coordinatorClass alloc] initWithDelegate:delegate.get()]);

        auto startedFirstSession = std::make_shared<bool>(false);
        [coordinator startAnimationForRange:NSMakeRange(0, 10) completion:makeBlockPtr([startedFirstSession] {
            *startedFirstSession = true;
        }).get()];
        EXPECT_TRUE(Util::waitFor([&] {
            return *startedFirstSession;
        }));

        // Hold the source textPreview call for the replacement so it suspends mid-internalAdd.
        size_t targetCall = delegate.get().textPreviewCallCount + 1;
        delegate.get().shouldHoldTextPreview = [targetCall](size_t callIndex, NSRange) {
            return callIndex == targetCall;
        };

        auto replacementOperationRan = std::make_shared<bool>(false);
        auto replacementRequestCompleted = std::make_shared<bool>(false);
        [coordinator requestReplacementWithProcessedRange:NSMakeRange(0, 10) finished:finished characterDelta:0 operation:makeBlockPtr([replacementOperationRan](void (^opCompletion)(void)) {
            *replacementOperationRan = true;
            opCompletion();
        }).get() completion:makeBlockPtr([replacementRequestCompleted] {
            *replacementRequestCompleted = true;
        }).get()];

        EXPECT_TRUE(Util::waitFor([&] {
            return delegate.get().heldTextPreviewCount == 1;
        }));

        // Starting a new animation resets the coordinator while the earlier replacement is in flight.
        delegate.get().shouldHoldTextPreview = nullptr;
        auto startedSecondSession = std::make_shared<bool>(false);
        [coordinator startAnimationForRange:NSMakeRange(0, 10) completion:makeBlockPtr([startedSecondSession] {
            *startedSecondSession = true;
        }).get()];

        [delegate releaseAllHeldTextPreviews];

        EXPECT_TRUE(Util::waitFor([&] {
            return *startedSecondSession && *replacementRequestCompleted;
        }));
        EXPECT_FALSE(*replacementOperationRan);

        auto flushed = std::make_shared<bool>(false);
        [coordinator flushReplacementsWithCompletionHandler:makeBlockPtr([flushed] {
            *flushed = true;
        }).get()];
        EXPECT_TRUE(Util::waitFor([&] {
            return *flushed;
        }));
        EXPECT_FALSE([coordinator hasActiveEffects]);
    }
}

TEST(IntelligenceTextEffectCoordinator, ResetDuringInFlightDestinationTextPreview)
{
    Class coordinatorClass = loadIntelligenceTextEffectCoordinatorClass(@"WKIntelligenceReplacementTextEffectCoordinator");
    ASSERT_NE(coordinatorClass, nil);

    RetainPtr delegate = adoptNS([[TestIntelligenceTextEffectCoordinatorDelegate alloc] init]);
    RetainPtr<id<TestWKIntelligenceTextEffectCoordinating>> coordinator = adoptNS([[coordinatorClass alloc] initWithDelegate:delegate.get()]);

    auto startedFirstSession = std::make_shared<bool>(false);
    [coordinator startAnimationForRange:NSMakeRange(0, 10) completion:makeBlockPtr([startedFirstSession] {
        *startedFirstSession = true;
    }).get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return *startedFirstSession;
    }));

    // Let the source textPreview (+1) and replacement operation complete, then hold destination textPreview (+2).
    size_t destinationCall = delegate.get().textPreviewCallCount + 2;
    delegate.get().shouldHoldTextPreview = [destinationCall](size_t callIndex, NSRange) {
        return callIndex == destinationCall;
    };

    auto replacementOperationRan = std::make_shared<bool>(false);
    auto replacementRequestCompleted = std::make_shared<bool>(false);
    [coordinator requestReplacementWithProcessedRange:NSMakeRange(0, 10) finished:YES characterDelta:0 operation:makeBlockPtr([replacementOperationRan](void (^opCompletion)(void)) {
        *replacementOperationRan = true;
        opCompletion();
    }).get() completion:makeBlockPtr([replacementRequestCompleted] {
        *replacementRequestCompleted = true;
    }).get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return *replacementOperationRan && delegate.get().heldTextPreviewCount == 1;
    }));

    delegate.get().shouldHoldTextPreview = nullptr;
    auto startedSecondSession = std::make_shared<bool>(false);
    [coordinator startAnimationForRange:NSMakeRange(0, 10) completion:makeBlockPtr([startedSecondSession] {
        *startedSecondSession = true;
    }).get()];

    [delegate releaseAllHeldTextPreviews];

    EXPECT_TRUE(Util::waitFor([&] {
        return *startedSecondSession && *replacementRequestCompleted;
    }));

    auto flushed = std::make_shared<bool>(false);
    [coordinator flushReplacementsWithCompletionHandler:makeBlockPtr([flushed] {
        *flushed = true;
    }).get()];
    EXPECT_TRUE(Util::waitFor([&] {
        return *flushed;
    }));
    EXPECT_FALSE([coordinator hasActiveEffects]);
}

TEST(IntelligenceTextEffectCoordinator, BackToBackStartAnimationAndRequestReplacementOrdering)
{
    Class coordinatorClass = loadIntelligenceTextEffectCoordinatorClass(@"WKIntelligenceReplacementTextEffectCoordinator");
    ASSERT_NE(coordinatorClass, nil);

    for (unsigned iteration = 0; iteration < 3; ++iteration) {
        RetainPtr delegate = adoptNS([[TestIntelligenceTextEffectCoordinatorDelegate alloc] init]);
        RetainPtr<id<TestWKIntelligenceTextEffectCoordinating>> coordinator = adoptNS([[coordinatorClass alloc] initWithDelegate:delegate.get()]);

        // Hold only the initial pondering textPreview (#1) until after the replacement has run.
        delegate.get().shouldHoldTextPreview = [](size_t callIndex, NSRange) {
            return callIndex == 1;
        };

        auto startCompleted = std::make_shared<bool>(false);
        auto operationRan = std::make_shared<bool>(false);
        auto replacementCompleted = std::make_shared<bool>(false);

        [coordinator startAnimationForRange:NSMakeRange(0, 10) completion:makeBlockPtr([startCompleted] {
            *startCompleted = true;
        }).get()];
        [coordinator requestReplacementWithProcessedRange:NSMakeRange(0, 10) finished:YES characterDelta:2 operation:makeBlockPtr([operationRan](void (^opCompletion)(void)) {
            *operationRan = true;
            opCompletion();
        }).get() completion:makeBlockPtr([replacementCompleted] {
            *replacementCompleted = true;
        }).get()];

        EXPECT_TRUE(Util::waitFor([&] {
            return *operationRan && *replacementCompleted && delegate.get().heldTextPreviewCount == 1;
        }));

        // Releasing the stale pondering preview after replacement began must not leave a zombie pondering effect.
        [delegate releaseAllHeldTextPreviews];

        EXPECT_TRUE(Util::waitFor([&] {
            return *startCompleted && delegate.get().lastSelectedRange.has_value();
        }));
        EXPECT_EQ(delegate.get().lastSelectedRange->location, 0UL);
        EXPECT_EQ(delegate.get().lastSelectedRange->length, 12UL);
        EXPECT_FALSE([coordinator hasActiveEffects]);
    }
}

TEST(IntelligenceTextEffectCoordinator, FlushDuringUnprocessedRangePonderingDoesNotDeadlock)
{
    Class coordinatorClass = loadIntelligenceTextEffectCoordinatorClass(@"WKIntelligenceReplacementTextEffectCoordinator");
    ASSERT_NE(coordinatorClass, nil);

    RetainPtr delegate = adoptNS([[TestIntelligenceTextEffectCoordinatorDelegate alloc] init]);
    RetainPtr<id<TestWKIntelligenceTextEffectCoordinating>> coordinator = adoptNS([[coordinatorClass alloc] initWithDelegate:delegate.get()]);

    delegate.get().onDecorate = [weakDelegate = WeakObjCPtr<TestIntelligenceTextEffectCoordinatorDelegate>(delegate.get())](NSRange) {
        auto strongDelegate = weakDelegate.get();
        if (!strongDelegate)
            return;
        size_t nextPreviewCall = strongDelegate.get().textPreviewCallCount + 1;
        strongDelegate.get().shouldHoldTextPreview = [nextPreviewCall](size_t callIndex, NSRange) {
            return callIndex == nextPreviewCall;
        };
    };

    [coordinator startAnimationForRange:NSMakeRange(0, 20) completion:^{ }];
    [coordinator requestReplacementWithProcessedRange:NSMakeRange(0, 10) finished:NO characterDelta:0 operation:^(void (^opCompletion)(void)) {
        opCompletion();
    } completion:^{ }];

    EXPECT_TRUE(Util::waitFor([&] {
        return delegate.get().decorateCallCount == 1 && delegate.get().heldTextPreviewCount == 1;
    }));

    auto flushed = std::make_shared<bool>(false);
    [coordinator flushReplacementsWithCompletionHandler:makeBlockPtr([flushed] {
        *flushed = true;
    }).get()];

    [delegate releaseAllHeldTextPreviews];

    EXPECT_TRUE(Util::waitFor([&] {
        return *flushed;
    }));
    EXPECT_FALSE([coordinator hasActiveEffects]);
}

TEST(IntelligenceTextEffectCoordinator, BackToBackStreamingReplacementsAndFlush)
{
    Class coordinatorClass = loadIntelligenceTextEffectCoordinatorClass(@"WKIntelligenceReplacementTextEffectCoordinator");
    ASSERT_NE(coordinatorClass, nil);

    RetainPtr delegate = adoptNS([[TestIntelligenceTextEffectCoordinatorDelegate alloc] init]);
    RetainPtr<id<TestWKIntelligenceTextEffectCoordinating>> coordinator = adoptNS([[coordinatorClass alloc] initWithDelegate:delegate.get()]);

    auto executionOrder = std::make_shared<Vector<int>>();
    auto flushed = std::make_shared<bool>(false);

    [coordinator startAnimationForRange:NSMakeRange(0, 20) completion:^{ }];
    [coordinator requestReplacementWithProcessedRange:NSMakeRange(0, 10) finished:NO characterDelta:2 operation:makeBlockPtr([executionOrder](void (^opCompletion)(void)) {
        executionOrder->append(1);
        opCompletion();
    }).get() completion:^{ }];
    [coordinator requestReplacementWithProcessedRange:NSMakeRange(10, 10) finished:YES characterDelta:-1 operation:makeBlockPtr([executionOrder](void (^opCompletion)(void)) {
        executionOrder->append(2);
        opCompletion();
    }).get() completion:^{ }];
    [coordinator flushReplacementsWithCompletionHandler:makeBlockPtr([flushed] {
        *flushed = true;
    }).get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return *flushed;
    }));
    ASSERT_EQ(executionOrder->size(), 2UL);
    EXPECT_EQ((*executionOrder)[0], 1);
    EXPECT_EQ((*executionOrder)[1], 2);
    EXPECT_FALSE([coordinator hasActiveEffects]);
}

TEST(IntelligenceTextEffectCoordinator, SmartReplyBackToBackStartReplaceAndFlush)
{
    Class coordinatorClass = loadIntelligenceTextEffectCoordinatorClass(@"WKIntelligenceSmartReplyTextEffectCoordinator");
    ASSERT_NE(coordinatorClass, nil);

    RetainPtr delegate = adoptNS([[TestIntelligenceTextEffectCoordinatorDelegate alloc] init]);
    RetainPtr<id<TestWKIntelligenceTextEffectCoordinating>> coordinator = adoptNS([[coordinatorClass alloc] initWithDelegate:delegate.get()]);

    auto executionOrder = std::make_shared<Vector<int>>();
    auto flushed = std::make_shared<bool>(false);

    [coordinator startAnimationForRange:NSMakeRange(0, 10) completion:^{ }];
    [coordinator requestReplacementWithProcessedRange:NSMakeRange(0, 10) finished:YES characterDelta:4 operation:makeBlockPtr([executionOrder](void (^opCompletion)(void)) {
        executionOrder->append(1);
        opCompletion();
    }).get() completion:^{ }];
    [coordinator requestReplacementWithProcessedRange:NSMakeRange(0, 14) finished:YES characterDelta:-2 operation:makeBlockPtr([executionOrder](void (^opCompletion)(void)) {
        executionOrder->append(2);
        opCompletion();
    }).get() completion:^{ }];
    [coordinator flushReplacementsWithCompletionHandler:makeBlockPtr([flushed] {
        *flushed = true;
    }).get()];

    EXPECT_TRUE(Util::waitFor([&] {
        return *flushed;
    }));
    ASSERT_EQ(executionOrder->size(), 2UL);
    EXPECT_EQ((*executionOrder)[0], 1);
    EXPECT_EQ((*executionOrder)[1], 2);
    EXPECT_FALSE([coordinator hasActiveEffects]);
}

} // namespace TestWebKitAPI

#endif // ENABLE(WRITING_TOOLS)
