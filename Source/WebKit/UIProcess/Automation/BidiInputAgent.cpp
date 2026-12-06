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

#include "config.h"
#include "BidiInputAgent.h"

#if ENABLE(WEBDRIVER_BIDI)

#include "AutomationProtocolObjects.h"
#include "Logging.h"
#include "WebAutomationSession.h"
#include "WebAutomationSessionMacros.h"
#include "WebDriverBidiProcessor.h"
#include "WebDriverBidiProtocolObjects.h"
#include "WebPageProxy.h"
#include <WebCore/FloatPoint.h>
#include <numbers>
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/TextBreakIterator.h>
#include <wtf/text/TextStream.h>

namespace WebKit::Automation {

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiInputActionsQueue);
WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiInputState);

const Source* BidiInputState::find(StringImpl* id) const
{
    auto it = m_inputStateMap.find(id);
    return it == m_inputStateMap.end() ? nullptr : &it->value;
}

void BidiInputState::add(StringImpl* id, Source source)
{
    m_inputStateMap.set(id, source);
}

#if ENABLE(WEBDRIVER_ACTIONS_API)
static SimulatedInputSourceType simulatedSourceType(const Source& source)
{
    auto type = SimulatedInputSourceType::Null;
    switch (source.type) {
    case SourceType::None:
        type = SimulatedInputSourceType::Null;
        break;
    case SourceType::Key:
        type = SimulatedInputSourceType::Keyboard;
        break;
    case SourceType::Wheel:
        type = SimulatedInputSourceType::Wheel;
        break;
    case SourceType::Pointer:
        switch (source.pointerType) {
        case PointerType::Mouse:
            type = SimulatedInputSourceType::Mouse;
            break;
        case PointerType::Pen:
            type = SimulatedInputSourceType::Pen;
            break;
        case PointerType::Touch:
            type = SimulatedInputSourceType::Touch;
            break;
        }
        break;
    }

// FIXME: Remove the platform-exclusive WEBDRIVER_*_INTERACTIONS guards and input source aliasing. <https://webkit.org/b/327296>
#if !ENABLE(WEBDRIVER_MOUSE_INTERACTIONS) && ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
    if (type == SimulatedInputSourceType::Mouse || type == SimulatedInputSourceType::Pen)
        type = SimulatedInputSourceType::Touch;
#elif ENABLE(WEBDRIVER_MOUSE_INTERACTIONS) && !ENABLE(WEBDRIVER_TOUCH_INTERACTIONS)
    if (type == SimulatedInputSourceType::Touch)
        type = SimulatedInputSourceType::Mouse;
#endif

    return type;
}

SimulatedInputSource& BidiInputState::simulatedSource(const Action& action) LIFETIME_BOUND
{
    auto* source = find(action.id);
    if (!source) {
        add(action.id, { action.sourceType, action.pointerType });
        source = find(action.id);
    }

    return m_simulatedSources.ensure(action.id, [&] {
        auto type = simulatedSourceType(*source);
        Ref simulatedSource = SimulatedInputSource::create(type);
        if (type == SimulatedInputSourceType::Mouse || type == SimulatedInputSourceType::Pen || type == SimulatedInputSourceType::Touch)
            simulatedSource->state.location = std::nullopt;
        return simulatedSource;
    }).iterator->value.get();
}
#endif

void BidiInputActionsQueue::enqueue(Command&& command)
{
    m_commands.append(WTF::move(command));
    if (!m_isRunningCommand)
        runNextCommand();
}

void BidiInputActionsQueue::runNextCommand()
{
    if (m_isPumpingCommands) {
        m_shouldPumpAgain = true;
        return;
    }

    Ref protectedThis { *this };
    m_isPumpingCommands = true;
    do {
        m_shouldPumpAgain = false;
        if (m_commands.isEmpty()) {
            m_isRunningCommand = false;
            m_runningCommandName = { };
            break;
        }

        m_isRunningCommand = true;
        auto command = m_commands.takeFirst();
        m_runningCommandName = command.name;
        LOG_WITH_STREAM(Automation, stream << "BidiInputActionsQueue["_s << this << "]: running "_s << m_runningCommandName);
        command.function([weakThis = WeakPtr { *this }] {
            if (RefPtr protectedThis = weakThis.get())
                protectedThis->runNextCommand();
        });
    } while (m_shouldPumpAgain);
    m_isPumpingCommands = false;
}

void BidiInputState::reset()
{
    m_inputStateMap.clear();
#if ENABLE(WEBDRIVER_ACTIONS_API)
    m_simulatedSources.clear();
#endif
    m_inputCancelList.clear();
}

static constexpr double maxSafeInteger = 9007199254740991.0;

static std::optional<double> numberValue(const JSON::Value& value)
{
    if (value.type() != JSON::Value::Type::Double && value.type() != JSON::Value::Type::Integer)
        return std::nullopt;

    return value.asDouble();
}

// Returns: nullopt = property absent; error string = invalid; value otherwise.
template<typename T> using PropertyResult = std::expected<std::optional<T>, RefPtr<StringImpl>>;

static PropertyResult<uint64_t> optionalUnsigned(const JSON::Object& object, StringImpl* name, double max = maxSafeInteger)
{
    RefPtr value = object.getValue(name);
    if (!value)
        return std::optional<uint64_t> { };

    auto integer = WebDriverBidiProcessor::integerValue(*value, 0, max);
    if (!integer)
        return makeUnexpected(makeString("'"_s, name, "' must be an integer between 0 and "_s, max));

    return std::optional<uint64_t> { static_cast<uint64_t>(*integer) };
}

static PropertyResult<double> optionalNumberInRange(const JSON::Object& object, StringImpl* name, double min, double max)
{
    RefPtr value = object.getValue(name);
    if (!value)
        return std::optional<double> { };

    auto number = numberValue(*value);
    if (!number || *number < min || *number > max)
        return makeUnexpected(makeString("'"_s, name, "' must be a number in range"_s));

    return std::optional<double> { *number };
}

static PropertyResult<int> optionalIntegerInRange(const JSON::Object& object, StringImpl* name, int min, int max)
{
    RefPtr value = object.getValue(name);
    if (!value)
        return std::optional<int> { };

    auto integer = WebDriverBidiProcessor::integerValue(*value, min, max);
    if (!integer)
        return makeUnexpected(makeString("'"_s, name, "' must be an integer in range"_s));

    return std::optional<int> { static_cast<int>(*integer) };
}

// https://w3c.github.io/webdriver/#dfn-process-a-pause-action
static std::expected<void, RefPtr<StringImpl>> processPauseAction(const JSON::Object& item, Action& action)
{
    auto duration = optionalUnsigned(item, "duration"_si);
    if (!duration)
        return makeUnexpected(duration.error());

    action.duration = *duration;
    return { };
}

static bool isSingleGraphemeCluster(StringImpl* string)
{
    if (isEmpty(string))
        return false;
    return WTF::numGraphemeClusters(string) == 1;
}

// is input.ElementOrigin (BiDi §7.9.2.1): { type: "element", element: script.SharedReference }.
static std::optional<RefPtr<StringImpl>> elementOriginSharedId(const JSON::Value& origin)
{
    RefPtr object = origin.asObject();
    if (!object || !equal(object->getString("type"_si), "element"_s))
        return std::nullopt;

    RefPtr element = object->getObject("element"_si);
    if (!element)
        return std::nullopt;

    auto remoteReference = WebDriverBidiProcessor::parseRemoteReference(*element);
    if (!remoteReference || !remoteReference->sharedId)
        return std::nullopt;

    return remoteReference->sharedId;
}

static std::expected<void, RefPtr<StringImpl>> processOrigin(const JSON::Object& item, Action& action, bool allowPointerOrigin)
{
    RefPtr origin = item.getValue("origin"_si);
    if (!origin) {
        action.origin = OriginType::Viewport;
        return { };
    }

    if (origin->type() == JSON::Value::Type::String) {
        auto string = origin->asString();
        if (equal(string, "viewport"_s)) {
            action.origin = OriginType::Viewport;
            return { };
        }

        if (equal(string, "pointer"_s) && allowPointerOrigin) {
            action.origin = OriginType::Pointer;
            return { };
        }

        return makeUnexpected("'origin' must be 'viewport', 'pointer', or an input.ElementOrigin"_s);
    }

    auto sharedId = elementOriginSharedId(*origin);
    if (!sharedId)
        return makeUnexpected("'origin' is not a valid input.ElementOrigin"_s);

    action.origin = OriginType::Element;
    action.originSharedId = *sharedId;
    return { };
}

// https://w3c.github.io/webdriver/#dfn-process-a-pointer-move-action
// The classic spec validates each property independently.
static std::expected<void, RefPtr<StringImpl>> processPointerProperties(const JSON::Object& item, Action& action)
{
    auto& p = action.properties;

    auto width = optionalUnsigned(item, "width"_si);
    if (!width)
        return makeUnexpected(width.error());
    p.width = *width;

    auto height = optionalUnsigned(item, "height"_si);
    if (!height)
        return makeUnexpected(height.error());
    p.height = *height;

    auto pressure = optionalNumberInRange(item, "pressure"_si, 0, 1);
    if (!pressure)
        return makeUnexpected(pressure.error());
    p.pressure = *pressure;

    auto tangentialPressure = optionalNumberInRange(item, "tangentialPressure"_si, -1, 1);
    if (!tangentialPressure)
        return makeUnexpected(tangentialPressure.error());
    p.tangentialPressure = *tangentialPressure;

    auto tiltX = optionalIntegerInRange(item, "tiltX"_si, -90, 90);
    if (!tiltX)
        return makeUnexpected(tiltX.error());
    p.tiltX = *tiltX;

    auto tiltY = optionalIntegerInRange(item, "tiltY"_si, -90, 90);
    if (!tiltY)
        return makeUnexpected(tiltY.error());
    p.tiltY = *tiltY;

    auto twist = optionalIntegerInRange(item, "twist"_si, 0, 359);
    if (!twist)
        return makeUnexpected(twist.error());
    p.twist = *twist;

    auto altitudeAngle = optionalNumberInRange(item, "altitudeAngle"_si, 0, std::numbers::pi / 2);
    if (!altitudeAngle)
        return makeUnexpected(altitudeAngle.error());
    p.altitudeAngle = *altitudeAngle;

    auto azimuthAngle = optionalNumberInRange(item, "azimuthAngle"_si, 0, 2 * std::numbers::pi);
    if (!azimuthAngle)
        return makeUnexpected(azimuthAngle.error());
    p.azimuthAngle = *azimuthAngle;

    return { };
}

static std::expected<void, RefPtr<StringImpl>> processButton(const JSON::Object& item, Action& action)
{
    RefPtr value = item.getValue("button"_si);
    auto button = value ? WebDriverBidiProcessor::integerValue(*value, 0, maxSafeInteger) : std::nullopt;
    if (!button)
        return makeUnexpected("'button' must be an integer between 0 and 2^53-1"_s);

    action.button = static_cast<uint64_t>(*button);
    return { };
}

static std::expected<void, RefPtr<StringImpl>> processPointerAction(const JSON::Object& item, Action& action)
{
    auto subtype = item.getString("type"_si);
    if (equal(subtype, "pause"_s)) {
        action.type = ActionType::Pause;
        return processPauseAction(item, action);
    }

    if (equal(subtype, "pointerDown"_s) || equal(subtype, "pointerUp"_s)) {
        action.type = equal(subtype, "pointerDown"_s) ? ActionType::PointerDown : ActionType::PointerUp;
        if (auto result = processButton(item, action); !result)
            return result;
        return processPointerProperties(item, action);
    }

    if (equal(subtype, "pointerMove"_s)) {
        action.type = ActionType::PointerMove;

        auto duration = optionalUnsigned(item, "duration"_si);
        if (!duration)
            return makeUnexpected(duration.error());
        action.duration = *duration;

        if (auto result = processOrigin(item, action, /* allowPointerOrigin */ true); !result)
            return result;

        RefPtr x = item.getValue("x"_si);
        RefPtr y = item.getValue("y"_si);
        auto xNumber = x ? numberValue(*x) : std::nullopt;
        auto yNumber = y ? numberValue(*y) : std::nullopt;
        if (!xNumber || !yNumber)
            return makeUnexpected("'x' and 'y' must be numbers"_s);
        action.x = *xNumber;
        action.y = *yNumber;

        return processPointerProperties(item, action);
    }

    if (equal(subtype, "pointerCancel"_s)) {
        action.type = ActionType::PointerCancel;
        return { };
    }

    return makeUnexpected("Unknown pointer action type"_s);
}

static std::expected<void, RefPtr<StringImpl>> processWheelAction(const JSON::Object& item, Action& action)
{
    auto subtype = item.getString("type"_si);
    if (equal(subtype, "pause"_s)) {
        action.type = ActionType::Pause;
        return processPauseAction(item, action);
    }

    if (!equal(subtype, "scroll"_s))
        return makeUnexpected("Unknown wheel action type"_s);

    action.type = ActionType::Scroll;

    auto duration = optionalUnsigned(item, "duration"_si);
    if (!duration)
        return makeUnexpected(duration.error());
    action.duration = *duration;

    // Wheel sources only support "viewport" or an element origin; "pointer" is rejected.
    if (auto result = processOrigin(item, action, /* allowPointerOrigin */ false); !result)
        return result;

    auto integerProperty = [&](ASCIILiteral name) -> std::optional<int64_t> {
        RefPtr value = item.getValue(StringImpl::create(name).ptr());
        auto integer = value ? WebDriverBidiProcessor::integerValue(*value, -maxSafeInteger, maxSafeInteger) : std::nullopt;
        return integer ? std::optional<int64_t> { static_cast<int64_t>(*integer) } : std::nullopt;
    };

    auto x = integerProperty("x"_s);
    auto y = integerProperty("y"_s);
    auto deltaX = integerProperty("deltaX"_s);
    auto deltaY = integerProperty("deltaY"_s);
    if (!x || !y || !deltaX || !deltaY)
        return makeUnexpected("'x', 'y', 'deltaX' and 'deltaY' must be integers"_s);

    action.x = *x;
    action.y = *y;
    action.deltaX = *deltaX;
    action.deltaY = *deltaY;
    return { };
}

static std::expected<void, RefPtr<StringImpl>> processKeyAction(const JSON::Object& item, Action& action)
{
    auto subtype = item.getString("type"_si);
    if (equal(subtype, "pause"_s)) {
        action.type = ActionType::Pause;
        return processPauseAction(item, action);
    }

    if (!equal(subtype, "keyDown"_s) && !equal(subtype, "keyUp"_s))
        return makeUnexpected("Unknown key action type"_s);

    action.type = equal(subtype, "keyDown"_s) ? ActionType::KeyDown : ActionType::KeyUp;

    RefPtr value = item.getValue("value"_si);
    // The spec currently leaves open whether "value" must be a single Unicode code point or a
    // single grapheme cluster (open editorial issue on dfn-process-a-key-action). We follow the
    // grapheme-cluster interpretation already used for classic Automation (see
    // WebAutomationSession.cpp's use of WTF::numGraphemeClusters for pressedCharKey).
    if (!value || value->type() != JSON::Value::Type::String || !isSingleGraphemeCluster(value->asString()))
        return makeUnexpected("'value' must be a single grapheme cluster"_s);

    action.value = value->asString();
    return { };
}

static std::expected<void, RefPtr<StringImpl>> processNullAction(const JSON::Object& item, Action& action)
{
    if (!equal(item.getString("type"_si), "pause"_s))
        return makeUnexpected("Null input sources only support 'pause'"_s);

    action.type = ActionType::Pause;
    return processPauseAction(item, action);
}

// https://w3c.github.io/webdriver/#dfn-process-an-input-source-action-sequence
static std::expected<Vector<Action>, RefPtr<StringImpl>> processInputSourceActionSequence(BidiInputState& state, const JSON::Value& sequenceValue)
{
    RefPtr sequence = sequenceValue.asObject();
    if (!sequence)
        return makeUnexpected("Each input source must be an object"_s);

    RefPtr typeValue = sequence->getValue("type"_si);
    if (!typeValue || typeValue->type() != JSON::Value::Type::String)
        return makeUnexpected("'type' must be a string"_s);
    auto typeString = typeValue->asString();
    SourceType type;
    if (equal(typeString, "none"_s))
        type = SourceType::None;
    else if (equal(typeString, "key"_s))
        type = SourceType::Key;
    else if (equal(typeString, "pointer"_s))
        type = SourceType::Pointer;
    else if (equal(typeString, "wheel"_s))
        type = SourceType::Wheel;
    else
        return makeUnexpected("'type' must be one of 'none', 'key', 'pointer', 'wheel'"_s);

    RefPtr idValue = sequence->getValue("id"_si);
    if (!idValue || idValue->type() != JSON::Value::Type::String)
        return makeUnexpected("'id' must be a string"_s);
    auto id = idValue->asString();

    PointerType pointerType = PointerType::Mouse;
    if (type == SourceType::Pointer) {
        // https://w3c.github.io/webdriver/#dfn-process-pointer-parameters
        if (RefPtr parameters = sequence->getValue("parameters"_si)) {
            RefPtr parametersObject = parameters->asObject();
            if (!parametersObject)
                return makeUnexpected("'parameters' must be an object"_s);

            if (RefPtr pointerTypeValue = parametersObject->getValue("pointerType"_si)) {
                if (pointerTypeValue->type() != JSON::Value::Type::String)
                    return makeUnexpected("'pointerType' must be a string"_s);

                auto value = pointerTypeValue->asString();
                if (equal(value, "mouse"_s))
                    pointerType = PointerType::Mouse;
                else if (equal(value, "pen"_s))
                    pointerType = PointerType::Pen;
                else if (equal(value, "touch"_s))
                    pointerType = PointerType::Touch;
                else
                    return makeUnexpected("'pointerType' must be 'mouse', 'pen' or 'touch'"_s);
            }
        }
    }

    // https://w3c.github.io/webdriver/#dfn-get-or-create-an-input-source
    if (auto* existing = state.find(id)) {
        if (existing->type != type)
            return makeUnexpected("An input source with this id already exists with a different type"_s);

        if (type == SourceType::Pointer && existing->pointerType != pointerType)
            return makeUnexpected("A pointer input source with this id already exists with a different pointerType"_s);
    } else
        state.add(id, { type, pointerType });

    RefPtr actionsValue = sequence->getValue("actions"_si);
    RefPtr actionItems = actionsValue ? actionsValue->asArray() : nullptr;
    if (!actionItems)
        return makeUnexpected("'actions' must be an array"_s);

    Vector<Action> actions(ReserveCapacityTag { }, actionItems->length());
    for (auto& actionItemValue : *actionItems) {
        RefPtr actionItem = actionItemValue->asObject();
        if (!actionItem)
            return makeUnexpected("Each action must be an object"_s);

        Action action;
        action.id = id;
        action.sourceType = type;
        action.pointerType = pointerType;

        std::expected<void, RefPtr<StringImpl>> result;
        switch (type) {
        case SourceType::None: result = processNullAction(*actionItem, action); break;
        case SourceType::Key: result = processKeyAction(*actionItem, action); break;
        case SourceType::Pointer: result = processPointerAction(*actionItem, action); break;
        case SourceType::Wheel: result = processWheelAction(*actionItem, action); break;
        }
        if (!result)
            return makeUnexpected(result.error());

        actions.append(WTF::move(action));
    }

    return actions;
}

static std::expected<ActionsByTick, RefPtr<StringImpl>> extractActionSequence(BidiInputState& state, const JSON::Array& actions)
{
    ActionsByTick actionsByTick;
    for (auto& sequence : actions) {
        auto sourceActions = processInputSourceActionSequence(state, sequence.get());
        if (!sourceActions)
            return makeUnexpected(sourceActions.error());

        Borrow borrowedSourceActions = sourceActions.value();
        for (size_t i = 0; i < sourceActions->size(); ++i) {
            if (actionsByTick.size() <= i)
                actionsByTick.constructAndAppend();
            borrow(actionsByTick)[i].append(WTF::move(borrowedSourceActions->at(i)));
        }
    }

    return actionsByTick;
}

#if ENABLE(WEBDRIVER_ACTIONS_API)

// https://w3c.github.io/webdriver/#keyboard-actions
static std::optional<VirtualKey> virtualKeyForKeyValue(StringImpl* value)
{
    if (length(value) != 1)
        return std::nullopt;

    switch (codeUnitAt(value, 0)) {
    case 0xE001: return VirtualKey::Cancel;
    case 0xE002: return VirtualKey::Help;
    case 0xE003: return VirtualKey::Backspace;
    case 0xE004: return VirtualKey::Tab;
    case 0xE005: return VirtualKey::Clear;
    case 0xE006: return VirtualKey::Return;
    case 0xE007: return VirtualKey::Enter;
    case 0xE008: return VirtualKey::Shift;
    case 0xE050: return VirtualKey::ShiftRight;
    case 0xE009: return VirtualKey::Control;
    case 0xE051: return VirtualKey::ControlRight;
    case 0xE00A: return VirtualKey::Alternate;
    case 0xE052: return VirtualKey::AlternateRight;
    case 0xE00B: return VirtualKey::Pause;
    case 0xE00C: return VirtualKey::Escape;
    case 0xE00D: return VirtualKey::Space;
    case 0xE00E: return VirtualKey::PageUp;
    case 0xE054: return VirtualKey::PageUpRight;
    case 0xE00F: return VirtualKey::PageDown;
    case 0xE055: return VirtualKey::PageDownRight;
    case 0xE010: return VirtualKey::End;
    case 0xE056: return VirtualKey::EndRight;
    case 0xE011: return VirtualKey::Home;
    case 0xE057: return VirtualKey::HomeRight;
    case 0xE012: return VirtualKey::LeftArrow;
    case 0xE058: return VirtualKey::LeftArrowRight;
    case 0xE013: return VirtualKey::UpArrow;
    case 0xE059: return VirtualKey::UpArrowRight;
    case 0xE014: return VirtualKey::RightArrow;
    case 0xE05A: return VirtualKey::RightArrowRight;
    case 0xE015: return VirtualKey::DownArrow;
    case 0xE05B: return VirtualKey::DownArrowRight;
    case 0xE016: return VirtualKey::Insert;
    case 0xE05C: return VirtualKey::InsertRight;
    case 0xE017: return VirtualKey::Delete;
    case 0xE05D: return VirtualKey::DeleteRight;
    case 0xE018: return VirtualKey::Semicolon;
    case 0xE019: return VirtualKey::Equals;
    case 0xE01A: return VirtualKey::NumberPad0;
    case 0xE01B: return VirtualKey::NumberPad1;
    case 0xE01C: return VirtualKey::NumberPad2;
    case 0xE01D: return VirtualKey::NumberPad3;
    case 0xE01E: return VirtualKey::NumberPad4;
    case 0xE01F: return VirtualKey::NumberPad5;
    case 0xE020: return VirtualKey::NumberPad6;
    case 0xE021: return VirtualKey::NumberPad7;
    case 0xE022: return VirtualKey::NumberPad8;
    case 0xE023: return VirtualKey::NumberPad9;
    case 0xE024: return VirtualKey::NumberPadMultiply;
    case 0xE025: return VirtualKey::NumberPadAdd;
    case 0xE026: return VirtualKey::NumberPadSeparator;
    case 0xE027: return VirtualKey::NumberPadSubtract;
    case 0xE028: return VirtualKey::NumberPadDecimal;
    case 0xE029: return VirtualKey::NumberPadDivide;
    case 0xE031: return VirtualKey::Function1;
    case 0xE032: return VirtualKey::Function2;
    case 0xE033: return VirtualKey::Function3;
    case 0xE034: return VirtualKey::Function4;
    case 0xE035: return VirtualKey::Function5;
    case 0xE036: return VirtualKey::Function6;
    case 0xE037: return VirtualKey::Function7;
    case 0xE038: return VirtualKey::Function8;
    case 0xE039: return VirtualKey::Function9;
    case 0xE03A: return VirtualKey::Function10;
    case 0xE03B: return VirtualKey::Function11;
    case 0xE03C: return VirtualKey::Function12;
    case 0xE03D: return VirtualKey::Meta;
    case 0xE053: return VirtualKey::MetaRight;
    default: return std::nullopt;
    }
}

// https://w3c.github.io/webdriver/#dfn-dispatch-a-pointerdown-action
static std::optional<MouseButton> mouseButtonForW3CButton(uint64_t button)
{
    switch (button) {
    case 0: return MouseButton::Left;
    case 1: return MouseButton::Middle;
    case 2: return MouseButton::Right;
// FIXME: Map the Back and Forward buttons on other ports. <https://webkit.org/b/329449>
#if PLATFORM(MAC)
    case 3: return MouseButton::Back;
    case 4: return MouseButton::Forward;
#endif
    default: return std::nullopt;
    }
}

// https://w3c.github.io/webdriver/#dfn-dispatch-tick-actions
static Inspector::CommandResult<Vector<SimulatedInputKeyFrame>> translateTicksToKeyFrames(BidiInputState& state, const ActionsByTick& actionsByTick, Vector<Action>* cancelEntries)
{
    HashMap<RefPtr<StringImpl>, SimulatedInputSourceState> projectedSourceStates;
    auto currentState = [&](const Action& action) -> SimulatedInputSourceState& {
        return projectedSourceStates.ensure(action.id, [&] {
            return state.simulatedSource(action).state;
        }).iterator->value;
    };

    Vector<SimulatedInputKeyFrame> keyFrames;
    for (auto& tick : borrow(actionsByTick)) {
        // https://w3c.github.io/webdriver/#dfn-computing-the-tick-duration
        std::optional<uint64_t> tickDuration;
        for (auto& action : borrow(tick)) {
            if (action.duration)
                tickDuration = std::max(tickDuration.value_or(0), *action.duration);
        }

        Vector<SimulatedInputKeyFrame::StateEntry> entries;
        for (auto& action : borrow(tick)) {
// FIXME: Remove the platform-exclusive WEBDRIVER_*_INTERACTIONS guards and input source aliasing. <https://webkit.org/b/327296>
#if !ENABLE(WEBDRIVER_WHEEL_INTERACTIONS)
            if (action.sourceType == SourceType::Wheel)
                SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "Wheel input sources are not yet supported."_s);
#endif
#if !ENABLE(WEBDRIVER_KEYBOARD_INTERACTIONS)
            if (action.sourceType == SourceType::Key)
                SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "Keyboard input sources are not yet supported."_s);
#endif

            auto& sourceState = currentState(action);
            sourceState.duration = std::nullopt;
            if (action.sourceType == SourceType::Pointer) {
                if (sourceState.mouseInteraction == MouseInteraction::Up)
                    sourceState.pressedMouseButton = std::nullopt;
                sourceState.mouseInteraction = std::nullopt;
                sourceState.origin = std::nullopt;
                sourceState.nodeHandle = std::nullopt;
                sourceState.location = std::nullopt;
            }
            if (action.sourceType == SourceType::Wheel) {
                sourceState.origin = std::nullopt;
                sourceState.nodeHandle = std::nullopt;
                sourceState.location = std::nullopt;
                sourceState.scrollDelta = std::nullopt;
            }
            switch (action.type) {
            case ActionType::Pause:
                break;
            case ActionType::KeyDown:
                if (auto virtualKey = virtualKeyForKeyValue(action.value))
                    sourceState.pressedVirtualKeys.add(normalizedVirtualKey(*virtualKey), *virtualKey);
                else {
#if ENABLE(WEBDRIVER_KEYBOARD_GRAPHEME_CLUSTERS)
                    sourceState.pressedCharKeys.add(action.value);
#else
                    auto charKey = pressedCharKey(action.value);
                    if (!charKey)
                        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "Invalid key value."_s);
                    sourceState.pressedCharKeys.add(*charKey);
#endif
                }
                if (cancelEntries) {
                    auto keyUp = action;
                    keyUp.type = ActionType::KeyUp;
                    cancelEntries->append(WTF::move(keyUp));
                }
                break;
            case ActionType::KeyUp:
                if (auto virtualKey = virtualKeyForKeyValue(action.value))
                    sourceState.pressedVirtualKeys.remove(normalizedVirtualKey(*virtualKey));
                else {
#if ENABLE(WEBDRIVER_KEYBOARD_GRAPHEME_CLUSTERS)
                    sourceState.pressedCharKeys.remove(action.value);
#else
                    auto charKey = pressedCharKey(action.value);
                    if (!charKey)
                        SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(InvalidParameter, "Invalid key value."_s);
                    sourceState.pressedCharKeys.remove(*charKey);
#endif
                }
                break;
            case ActionType::PointerDown: {
                // https://w3c.github.io/webdriver/#dfn-dispatch-a-pointerdown-action
                auto button = mouseButtonForW3CButton(action.button);
                if (!button)
                    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This mouse button is not supported."_s);
                if (sourceState.pressedMouseButton == button)
                    break;
                if (sourceState.pressedMouseButton)
                    SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "Pressing more than one mouse button at a time is not supported."_s);
                sourceState.pressedMouseButton = button;
                sourceState.mouseInteraction = MouseInteraction::Down;
                if (cancelEntries) {
                    auto pointerUp = action;
                    pointerUp.type = ActionType::PointerUp;
                    pointerUp.duration = std::nullopt;
                    cancelEntries->append(WTF::move(pointerUp));
                }
                break;
            }
            case ActionType::PointerUp: {
                // https://w3c.github.io/webdriver/#dfn-dispatch-a-pointerup-action
                auto button = mouseButtonForW3CButton(action.button);
                if (!button || sourceState.pressedMouseButton != button)
                    break;
                sourceState.mouseInteraction = MouseInteraction::Up;
                break;
            }
            case ActionType::PointerMove:
                // https://w3c.github.io/webdriver/#dfn-dispatch-a-pointermove-action
                sourceState.mouseInteraction = MouseInteraction::Move;
                switch (action.origin) {
                case OriginType::Pointer:
                    sourceState.origin = MouseMoveOrigin::Pointer;
                    break;
                case OriginType::Viewport:
                    sourceState.origin = MouseMoveOrigin::Viewport;
                    break;
                case OriginType::Element:
                    sourceState.origin = MouseMoveOrigin::Element;
                    sourceState.nodeHandle = action.originSharedId;
                    break;
                }
                sourceState.location = WebCore::flooredIntPoint(WebCore::FloatPoint(action.x, action.y));
                break;
            case ActionType::Scroll:
                switch (action.origin) {
                case OriginType::Viewport:
                    sourceState.origin = MouseMoveOrigin::Viewport;
                    break;
                case OriginType::Element:
                    sourceState.origin = MouseMoveOrigin::Element;
                    sourceState.nodeHandle = action.originSharedId;
                    break;
                case OriginType::Pointer:
                    ASSERT_NOT_REACHED();
                    return makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME_AND_DETAILS(InvalidParameter, "Invalid origin for a wheel source."_s));
                }
                sourceState.location = WebCore::flooredIntPoint(WebCore::FloatPoint(action.x, action.y));
                sourceState.scrollDelta = WebCore::IntSize(clampTo<int>(action.deltaX), clampTo<int>(action.deltaY));
                break;
            default:
                SYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS(NotImplemented, "This input source type is not supported yet."_s);
            }
            auto duration = action.duration;
            if (!duration && (action.type == ActionType::PointerMove || action.type == ActionType::Scroll))
                duration = tickDuration;
            if (duration)
                sourceState.duration = Seconds::fromMilliseconds(*duration);
            Ref simulatedSource = state.simulatedSource(action);
            entries.append({ simulatedSource.get(), sourceState });
        }
        keyFrames.append(SimulatedInputKeyFrame { WTF::move(entries) });
    }

    return keyFrames;
}

static Inspector::CommandResult<Vector<SimulatedInputKeyFrame>> keyFramesForActions(BidiInputState& state, const ActionsByTick& actionsByTick)
{
    Vector<Action> newCancelEntries;
    auto keyFrames = translateTicksToKeyFrames(state, actionsByTick, &newCancelEntries);
    if (!keyFrames)
        return keyFrames;

    state.inputCancelList().appendVector(WTF::move(newCancelEntries));
    return keyFrames;
}

// https://w3c.github.io/webdriver/#dfn-dispatch-tick-actions
static Inspector::CommandResult<Vector<SimulatedInputKeyFrame>> keyFramesForUndoActions(BidiInputState& state, Vector<Action>&& undoActions)
{
    ActionsByTick ticks(ReserveCapacityTag { }, undoActions.size());
    for (auto& action : borrow(undoActions)) {
        Vector<Action> tick;
        tick.append(WTF::move(action));
        ticks.append(WTF::move(tick));
    }

    return translateTicksToKeyFrames(state, ticks, nullptr);
}

#endif // ENABLE(WEBDRIVER_ACTIONS_API)

} // namespace WebKit::Automation

namespace WebKit {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(BidiInputAgent);

BidiInputAgent::BidiInputAgent(WebAutomationSession& session, BackendDispatcher& backendDispatcher)
    : m_session(session)
    , m_inputDomainDispatcher(BidiInputBackendDispatcher::create(backendDispatcher, this))
{
}

BidiInputAgent::~BidiInputAgent() = default;

Automation::BidiInputState& BidiInputAgent::inputStateForTopLevelContext(StringImpl* pageHandle) LIFETIME_BOUND
{
    return m_inputStates.ensure(pageHandle, [] {
        return Automation::BidiInputState::create();
    }).iterator->value.get();
}

void BidiInputAgent::willClosePage(StringImpl* pageHandle)
{
#if ENABLE(WEBDRIVER_MOUSE_INTERACTIONS)
    RefPtr session = m_session;
    RefPtr inputState = m_inputStates.get(pageHandle);
    if (session && inputState) {
        for (auto& source : inputState->simulatedSources().values()) {
            auto& sourceState = source->state;
            if (sourceState.pressedMouseButton && sourceState.mouseInteraction != MouseInteraction::Up)
                session->forgetPressedMouseButton(*sourceState.pressedMouseButton);
        }
    }
#endif

    m_inputStates.remove(pageHandle);
}

#if ENABLE(WEBDRIVER_ACTIONS_API)
static void dispatchKeyFrames(WebAutomationSession& session, Automation::BidiInputState& state, StringImpl* pageHandle, StringImpl* frameHandle, CommandResult<Vector<SimulatedInputKeyFrame>>&& keyFrames, Function<void()>&& beforeReply, CommandCallback<void>&& callback, CompletionHandler<void()>&& done)
{
    if (!keyFrames) {
        callback(makeUnexpected(keyFrames.error()));
        return done();
    }

    // The keyframes reference SimulatedInputSources owned by the state.
    auto reply = [protectedSession = Ref { session }, inputState = Ref { state }, pageHandle = RefPtr { pageHandle }, beforeReply = WTF::move(beforeReply), callback = WTF::move(callback), done = WTF::move(done)](std::optional<AutomationCommandError> error) mutable {
        // https://w3c.github.io/webdriver-bidi/#get-a-navigable
        RefPtr page = protectedSession->webPageProxyForHandle(pageHandle);
        if (!page || page->isClosed())
            error = AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound);

        if (beforeReply)
            beforeReply();

        if (error)
            callback(makeUnexpected(error->toProtocolString()));
        else
            callback({ });
        done();
    };

    RefPtr page = session.webPageProxyForHandle(pageHandle);
    if (!page || page->isClosed())
        return reply(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));

    bool frameNotFound = false;
    auto frameID = session.webFrameIDForHandle(frameHandle, frameNotFound);
    if (frameNotFound)
        return reply(AUTOMATION_COMMAND_ERROR_WITH_NAME(FrameNotFound));

    session.runBidiInteractionSequence(*page, frameID, WTF::move(*keyFrames), state.simulatedSources(), WTF::move(reply));
}
#endif

void BidiInputAgent::performActions(StringImpl* context, Ref<JSON::Array>&& actions, CommandCallback<void>&& callback)
{
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    // "Let navigable be the result of trying to get a navigable with navigable id."
    auto handles = session->extractBrowsingContextHandles(context);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto& [pageHandle, frameHandle] = handles.value();

    Ref inputState = inputStateForTopLevelContext(pageHandle);
    auto actionsByTick = Automation::extractActionSequence(inputState, actions.get());
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(!actionsByTick, InvalidParameter, actionsByTick.error());

#if ENABLE(WEBDRIVER_ACTIONS_API)
    // https://w3c.github.io/webdriver/#dfn-actions-queue
    inputState->actionsQueue().enqueue({ "performActions"_s, [weakSession = WeakPtr { *session }, inputState, pageHandle, frameHandle, actionsByTick = WTF::move(*actionsByTick), callback = WTF::move(callback)](CompletionHandler<void()>&& done) mutable {
        RefPtr session = weakSession.get();
        if (!session) {
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
            return done();
        }

        // https://w3c.github.io/webdriver/#dfn-dispatch-actions
        auto keyFrames = Automation::keyFramesForActions(inputState, actionsByTick);
        dispatchKeyFrames(*session, inputState, pageHandle, frameHandle, WTF::move(keyFrames), { }, WTF::move(callback), WTF::move(done));
    } });
#else
    ASYNC_FAIL_WITH_PREDEFINED_ERROR(NotImplemented);
#endif
}

void BidiInputAgent::releaseActions(StringImpl* context, CommandCallback<void>&& callback)
{
    RefPtr session = m_session.get();
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    auto handles = session->extractBrowsingContextHandles(context);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto& [pageHandle, frameHandle] = handles.value();

    Ref inputState = inputStateForTopLevelContext(pageHandle);

#if ENABLE(WEBDRIVER_ACTIONS_API)
    // https://w3c.github.io/webdriver/#dfn-actions-queue
    inputState->actionsQueue().enqueue({ "releaseActions"_s, [weakSession = WeakPtr { *session }, inputState, pageHandle, frameHandle, callback = WTF::move(callback)](CompletionHandler<void()>&& done) mutable {
        RefPtr session = weakSession.get();
        if (!session) {
            callback(makeUnexpected(STRING_FOR_PREDEFINED_ERROR_NAME(InternalError)));
            return done();
        }

        // https://w3c.github.io/webdriver/#dfn-input-cancel-list
        auto undoActions = std::exchange(inputState->inputCancelList(), { });
        undoActions.reverse();
        auto keyFrames = Automation::keyFramesForUndoActions(inputState, WTF::move(undoActions));

        // https://w3c.github.io/webdriver/#dfn-reset-the-input-state
        dispatchKeyFrames(*session, inputState, pageHandle, frameHandle, WTF::move(keyFrames), [inputState] {
            inputState->reset();
        }, WTF::move(callback), WTF::move(done));
    } });
#else
    inputState->reset();
    callback({ });
#endif
}

void BidiInputAgent::setFiles(StringImpl* context, Ref<JSON::Object>&& element, Ref<JSON::Array>&& files, CommandCallback<void>&& callback)
{
    RefPtr session = m_session;
    ASYNC_FAIL_WITH_PREDEFINED_ERROR_IF(!session, InternalError);

    auto handles = session->extractBrowsingContextHandles(context);
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(handles);
    auto& [pageHandle, frameHandle] = handles.value();

    auto nodeHandle = session->nodeHandleForSharedReference(element.get());
    ASYNC_FAIL_IF_UNEXPECTED_RESULT(nodeHandle);

    Vector<RefPtr<StringImpl>> paths;
    for (auto& value : files.get()) {
        ASYNC_FAIL_WITH_PREDEFINED_ERROR_AND_DETAILS_IF(value->type() != JSON::Value::Type::String, InvalidParameter, "'files' must be an array of strings"_s);
        paths.append(value->asString());
    }

    session->setFilesForBidi(pageHandle, frameHandle, *nodeHandle, WTF::move(paths), [callback = WTF::move(callback)](std::optional<AutomationCommandError> error) mutable {
        if (error)
            callback(makeUnexpected(error->toProtocolString()));
        else
            callback({ });
    });
}

} // namespace WebKit

#endif // ENABLE(WEBDRIVER_BIDI)
