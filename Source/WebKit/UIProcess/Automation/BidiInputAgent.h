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

#pragma once

#if ENABLE(WEBDRIVER_BIDI)

#if ENABLE(WEBDRIVER_ACTIONS_API)
#include "SimulatedInputDispatcher.h"
#endif
#include "WebDriverBidiBackendDispatchers.h"
#include <wtf/CompletionHandler.h>
#include <wtf/Deque.h>
#include <wtf/Function.h>
#include <wtf/HashMap.h>
#include <wtf/JSONValues.h>
#include <wtf/RefCounted.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

namespace WebKit::Automation {

enum class SourceType : uint8_t { None, Key, Pointer, Wheel };
enum class PointerType : uint8_t { Mouse, Pen, Touch };
enum class ActionType : uint8_t { Pause, KeyDown, KeyUp, PointerDown, PointerUp, PointerMove, PointerCancel, Scroll };
enum class OriginType : uint8_t { Viewport, Pointer, Element };

struct PointerProperties {
    std::optional<uint64_t> width;
    std::optional<uint64_t> height;
    std::optional<double> pressure;
    std::optional<double> tangentialPressure;
    std::optional<int> tiltX;
    std::optional<int> tiltY;
    std::optional<int> twist;
    std::optional<double> altitudeAngle;
    std::optional<double> azimuthAngle;
};

// One action object from the spec (https://w3c.github.io/webdriver/#dfn-action-object).
struct Action {
    RefPtr<StringImpl> id;
    SourceType sourceType { SourceType::None };
    PointerType pointerType { PointerType::Mouse };
    ActionType type { ActionType::Pause };
    std::optional<uint64_t> duration;
    RefPtr<StringImpl> value; // keyDown / keyUp: a single grapheme cluster.
    uint64_t button { 0 };
    double x { 0 };
    double y { 0 };
    int64_t deltaX { 0 };
    int64_t deltaY { 0 };
    OriginType origin { OriginType::Viewport };
    RefPtr<StringImpl> originSharedId; // Only for OriginType::Element.
    PointerProperties properties;
};

using ActionsByTick = Vector<Vector<Action>>;

struct Source {
    SourceType type;
    PointerType pointerType { PointerType::Mouse };
};

// https://w3c.github.io/webdriver/#dfn-actions-queue
class BidiInputActionsQueue : public RefCountedAndCanMakeWeakPtr<BidiInputActionsQueue> {
    WTF_MAKE_TZONE_ALLOCATED(BidiInputActionsQueue);
public:
    static Ref<BidiInputActionsQueue> create() { return adoptRef(*new BidiInputActionsQueue); }

    struct Command {
        ASCIILiteral name;
        Function<void(CompletionHandler<void()>&&)> function;
    };

    void enqueue(Command&&);

private:
    BidiInputActionsQueue() = default;

    void runNextCommand();

    Deque<Command> m_commands;
    ASCIILiteral m_runningCommandName;
    bool m_isRunningCommand { false };
    bool m_isPumpingCommands { false };
    bool m_shouldPumpAgain { false };
};

// https://w3c.github.io/webdriver/#dfn-input-state — one per (session, top-level traversable).
class BidiInputState : public RefCounted<BidiInputState> {
    WTF_MAKE_TZONE_ALLOCATED(BidiInputState);
public:
    static Ref<BidiInputState> create() { return adoptRef(*new BidiInputState); }

    const Source* find(StringImpl* id) const;
    void add(StringImpl* id, Source);

#if ENABLE(WEBDRIVER_ACTIONS_API)
    SimulatedInputSource& simulatedSource(const Action&) LIFETIME_BOUND;
    const HashMap<RefPtr<StringImpl>, Ref<SimulatedInputSource>>& simulatedSources() const LIFETIME_BOUND { return m_simulatedSources; }
#endif

    // https://w3c.github.io/webdriver/#dfn-input-cancel-list
    Vector<Action>& inputCancelList() LIFETIME_BOUND { return m_inputCancelList; }

    BidiInputActionsQueue& actionsQueue() LIFETIME_BOUND { return m_actionsQueue.get(); }

    void reset();

private:
    BidiInputState() = default;

    HashMap<RefPtr<StringImpl>, Source> m_inputStateMap;
#if ENABLE(WEBDRIVER_ACTIONS_API)
    HashMap<RefPtr<StringImpl>, Ref<SimulatedInputSource>> m_simulatedSources;
#endif
    Vector<Action> m_inputCancelList;
    const Ref<BidiInputActionsQueue> m_actionsQueue { BidiInputActionsQueue::create() };
};

} // namespace WebKit::Automation

namespace WebKit {

class WebAutomationSession;

class BidiInputAgent final : public Inspector::BidiInputBackendDispatcherHandler {
    WTF_MAKE_TZONE_ALLOCATED(BidiInputAgent);
public:
    BidiInputAgent(WebAutomationSession&, Inspector::BackendDispatcher&);
    ~BidiInputAgent() override;

    void performActions(StringImpl* context, Ref<JSON::Array>&& actions, Inspector::CommandCallback<void>&&) override;
    void releaseActions(StringImpl* context, Inspector::CommandCallback<void>&&) override;
    void setFiles(StringImpl* context, Ref<JSON::Object>&& element, Ref<JSON::Array>&& files, Inspector::CommandCallback<void>&&) override;

    void willClosePage(StringImpl* pageHandle);

private:
    // https://w3c.github.io/webdriver/#dfn-get-the-input-state — keyed by top-level context handle.
    Automation::BidiInputState& inputStateForTopLevelContext(StringImpl* pageHandle) LIFETIME_BOUND;

    WeakPtr<WebAutomationSession> m_session;
    const Ref<Inspector::BidiInputBackendDispatcher> m_inputDomainDispatcher;
    // Queued commands and in-flight dispatches also hold a Ref, so a state can outlive its entry here after willClosePage().
    HashMap<RefPtr<StringImpl>, Ref<Automation::BidiInputState>> m_inputStates;
};

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
