/*
 * Copyright (C) 2018, 2019 Apple Inc. All rights reserved.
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

#pragma once

#if ENABLE(WEBDRIVER_ACTIONS_API)

#include <WebCore/FloatPoint.h>
#include <WebCore/FloatSize.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/IntPoint.h>
#include <wtf/CompletionHandler.h>
#include <wtf/Deque.h>
#include <wtf/ListHashSet.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RunLoop.h>
#include <wtf/Seconds.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace Inspector { namespace Protocol { namespace Automation {
enum class ErrorMessage;
enum class KeyboardInteractionType;
enum class MouseButton;
enum class MouseInteraction;
enum class MouseMoveOrigin;
enum class VirtualKey;
} } }

namespace WebKit {

class AutomationCommandError;
enum class NodeHandleKind : bool;
using AutomationCompletionHandler = WTF::CompletionHandler<void(std::optional<AutomationCommandError>)>;

class WebPageProxy;

using KeyboardInteraction = Inspector::Protocol::Automation::KeyboardInteractionType;
using VirtualKey = Inspector::Protocol::Automation::VirtualKey;
using VirtualKeyMap = HashMap<VirtualKey, VirtualKey, WTF::IntHash<VirtualKey>>;

// https://w3c.github.io/webdriver/#dfn-normalised-key-value
NODELETE VirtualKey normalizedVirtualKey(VirtualKey);

#if ENABLE(WEBDRIVER_KEYBOARD_GRAPHEME_CLUSTERS)
// A CharKey must only ever represent a single unicode codepoint or a single grapheme cluster.
using CharKey = RefPtr<StringImpl>;
using CharKeySet = ListHashSet<RefPtr<StringImpl>>;
#else
using CharKey = char32_t;
using CharKeySet = ListHashSet<uint32_t>;

std::optional<CharKey> pressedCharKey(StringImpl*);
#endif
using MouseButton = Inspector::Protocol::Automation::MouseButton;
using MouseInteraction = Inspector::Protocol::Automation::MouseInteraction;
using MouseMoveOrigin = Inspector::Protocol::Automation::MouseMoveOrigin;
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
using KeyboardInteractionSpec = std::pair<KeyboardInteraction, Variant<VirtualKey, CharKey>>;
#endif

enum class SimulatedInputSourceType {
    Null, // Used to induce a minimum duration.
    Keyboard,
    Mouse,
    Touch,
    Wheel,
    Pen,
};

enum class TouchInteraction {
    TouchDown,
    MoveTo,
    LiftUp,
};

struct SimulatedInputSourceState {
    CharKeySet pressedCharKeys;
    VirtualKeyMap pressedVirtualKeys;
    std::optional<MouseButton> pressedMouseButton;
    std::optional<MouseInteraction> mouseInteraction;
    std::optional<MouseMoveOrigin> origin;
    std::optional<RefPtr<StringImpl>> nodeHandle;
    std::optional<WebCore::IntPoint> location;
    std::optional<WebCore::IntSize> scrollDelta;
    std::optional<Seconds> duration;

    static SimulatedInputSourceState emptyStateForSourceType(SimulatedInputSourceType);
};

struct SimulatedInputSource : public RefCounted<SimulatedInputSource> {
public:
    SimulatedInputSourceType type;

    // The last state associated with this input source.
    SimulatedInputSourceState state;

    static Ref<SimulatedInputSource> create(SimulatedInputSourceType type)
    {
        return adoptRef(*new SimulatedInputSource(type));
    }

private:
    SimulatedInputSource(SimulatedInputSourceType type)
        : type(type)
        , state(SimulatedInputSourceState::emptyStateForSourceType(type))
    { }
};

struct SimulatedInputKeyFrame {
public:
    using StateEntry = std::pair<SimulatedInputSource&, SimulatedInputSourceState>;

    // The keyframe that resets every input source (§17.6 Release Actions) may change several keys at
    // once; a keyframe from a tick changes at most one per input source.
    enum class IsResetKeyFrame : bool { No, Yes };

    explicit SimulatedInputKeyFrame(Vector<StateEntry>&&, IsResetKeyFrame = IsResetKeyFrame::No);
    Seconds maximumDuration() const;

    static SimulatedInputKeyFrame keyFrameFromStateOfInputSources(const HashMap<RefPtr<StringImpl>, Ref<SimulatedInputSource>>&);
    static SimulatedInputKeyFrame keyFrameToResetInputSources(const HashMap<RefPtr<StringImpl>, Ref<SimulatedInputSource>>&);

    Vector<StateEntry> states;
    IsResetKeyFrame isResetKeyFrame { IsResetKeyFrame::No };
};

struct SimulatedInputViewport {
    WebCore::FloatPoint originInMainFrameViewport;
    WebCore::FloatSize size;
};

struct SimulatedInputRunOptions {
    std::optional<SimulatedInputViewport> viewport;
    bool interpolatePointerMoves { false };
    NodeHandleKind elementOriginHandleKind { };
    // FIXME: Classic sends each scroll's own delta too, so it shouldn't diff consecutive states either. <https://webkit.org/b/332993>
    bool scrollDeltasArePerAction { false };
    // FIXME: Classic should spread a scroll over its duration too. <https://webkit.org/b/333196>
    bool interpolateScrolls { false };
};

class SimulatedInputDispatcher : public RefCountedAndCanMakeWeakPtr<SimulatedInputDispatcher> {
    WTF_MAKE_NONCOPYABLE(SimulatedInputDispatcher);
public:
    class Client {
    public:
        virtual ~Client() { }
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
        virtual void simulateMouseInteraction(WebPageProxy&, MouseInteraction, MouseButton, const WebCore::IntPoint& locationInView, StringImpl* pointerType, AutomationCompletionHandler&&) = 0;
        virtual void clearDoubleClicks() = 0;
#endif
#if ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
        virtual void simulateTouchInteraction(WebPageProxy&, TouchInteraction, const WebCore::IntPoint& locationInView, std::optional<Seconds> duration, AutomationCompletionHandler&&) = 0;
#endif
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
        virtual void simulateKeyboardInteraction(WebPageProxy&, KeyboardInteraction, Variant<VirtualKey, CharKey>&&, AutomationCompletionHandler&&) = 0;
#endif
#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
        virtual void simulateWheelInteraction(WebPageProxy&, const WebCore::IntPoint& locationInView, const WebCore::IntSize& delta, AutomationCompletionHandler&&) = 0;
#endif
        virtual void viewportInViewCenterPointOfElement(WebPageProxy&, std::optional<WebCore::FrameIdentifier>, StringImpl* nodeHandle, NodeHandleKind, Function<void (std::optional<WebCore::IntPoint>, std::optional<AutomationCommandError>)>&&) = 0;
    };

    static Ref<SimulatedInputDispatcher> create(WebPageProxy& page, SimulatedInputDispatcher::Client& client)
    {
        return adoptRef(*new SimulatedInputDispatcher(page, client));
    }

    ~SimulatedInputDispatcher();

    void run(std::optional<WebCore::FrameIdentifier>, Vector<SimulatedInputKeyFrame>&& keyFrames, const HashMap<RefPtr<StringImpl>, Ref<SimulatedInputSource>>& inputSources, SimulatedInputRunOptions, AutomationCompletionHandler&&);
    void cancel(AutomationCommandError);

    NODELETE bool isActive() const;

private:
    SimulatedInputDispatcher(WebPageProxy&, SimulatedInputDispatcher::Client&);

    void transitionToNextKeyFrame();
    void transitionBetweenKeyFrames(AutomationCompletionHandler&&);

    void transitionToNextInputSourceState();
    void transitionInputSourceToState(SimulatedInputSource&, SimulatedInputSourceState& newState, AutomationCompletionHandler&&);
#if ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
    void dispatchKeyboardInteractions(Vector<KeyboardInteractionSpec>&&, size_t nextIndex, AutomationCompletionHandler&&);
#endif
    void finishDispatching(std::optional<AutomationCommandError>);

    void keyFrameTransitionDurationTimerFired();
    bool isKeyFrameTransitionComplete() const;
    void finishKeyFrameTransitionIfComplete();
    void failKeyFrameTransition(AutomationCommandError);

    WebCore::IntPoint currentLocationOfSource(const SimulatedInputSourceState&) const;
    void resolveLocation(const WebCore::IntPoint& currentLocation, std::optional<WebCore::IntPoint> location, MouseMoveOrigin, std::optional<RefPtr<StringImpl>> nodeHandle, Function<void (std::optional<WebCore::IntPoint>, std::optional<AutomationCommandError>)>&&);

#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    struct PointerMoveInterpolation {
        Ref<SimulatedInputSource> inputSource;
        WebCore::IntPoint start;
        WebCore::IntPoint end;
        MouseButton button;
        RefPtr<StringImpl> pointerType;
        MonotonicTime startTime;
        Seconds duration;
        Seconds stepInterval;
        WebCore::IntPoint lastDispatchedLocation;
        MonotonicTime lastDispatchTime;
        WebCore::IntPoint lastDeliveredLocation;
    };

    void startPointerMoveInterpolation(SimulatedInputSource&, const WebCore::IntPoint& start, const WebCore::IntPoint& end, MouseButton, StringImpl* pointerType, Seconds duration);
    void pointerMoveInterpolationTimerFired();

    struct PendingMouseInteraction {
        MouseInteraction interaction;
        MouseButton button;
        WebCore::IntPoint location;
        RefPtr<StringImpl> pointerType;
        AutomationCompletionHandler completionHandler;
    };

    void enqueueMouseInteraction(MouseInteraction, MouseButton, const WebCore::IntPoint&, StringImpl* pointerType, AutomationCompletionHandler&&);
    void dispatchNextMouseInteraction();
#endif

#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    struct ScrollInterpolation {
        Ref<SimulatedInputSource> inputSource;
        WebCore::IntPoint location;
        WebCore::IntSize totalDelta;
        MonotonicTime startTime;
        Seconds duration;
        Seconds stepInterval;
        WebCore::IntSize dispatchedDelta;
        MonotonicTime lastDispatchTime;
        WebCore::IntSize deliveredDelta;
    };

    void startScrollInterpolation(SimulatedInputSource&, const WebCore::IntPoint& location, const WebCore::IntSize& totalDelta, Seconds duration);
    void scrollInterpolationTimerFired();

    struct PendingWheelInteraction {
        WebCore::IntPoint location;
        WebCore::IntSize delta;
        AutomationCompletionHandler completionHandler;
    };

    void enqueueWheelInteraction(const WebCore::IntPoint&, const WebCore::IntSize& delta, AutomationCompletionHandler&&);
    void dispatchNextWheelInteraction();
#endif

    WeakRef<WebPageProxy> m_page;
    SimulatedInputDispatcher::Client& m_client;

    std::optional<WebCore::FrameIdentifier> m_frameID;
    AutomationCompletionHandler m_runCompletionHandler;
    AutomationCompletionHandler m_keyFrameTransitionCompletionHandler;
    RunLoop::Timer m_keyFrameTransitionDurationTimer;
    MonotonicTime m_keyFrameStartTime;
    SimulatedInputRunOptions m_options;

#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    RunLoop::Timer m_pointerMoveInterpolationTimer;
    Vector<PointerMoveInterpolation> m_pointerMoveInterpolations;
    Deque<PendingMouseInteraction> m_pendingMouseInteractions;
    bool m_isDispatchingMouseInteraction { false };
#endif

#if ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
    RunLoop::Timer m_scrollInterpolationTimer;
    Vector<ScrollInterpolation> m_scrollInterpolations;
    Deque<PendingWheelInteraction> m_pendingWheelInteractions;
    bool m_isDispatchingWheelInteraction { false };
#endif

    Vector<SimulatedInputKeyFrame> m_keyframes;
    uint64_t m_runCompletionCount { 0 };

    // The position within m_keyframes.
    unsigned m_keyframeIndex { 0 };

    // The position within the input source state vector at m_keyframes[m_keyframeIndex].
    // Events that reflect input source state transitions are dispatched serially based on this order.
    unsigned m_inputSourceStateIndex { 0 };
};

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_ACTIONS_API)
