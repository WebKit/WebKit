/*
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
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

#include "config.h"
#include "SimulatedClick.h"

#include "DOMRect.h"
#include "DataTransfer.h"
#include "Document.h"
#include "Element.h"
#include "EventNames.h"
#include "JSMouseEvent.h"
#include "JSPointerEvent.h"
#include "MouseEvent.h"
#include "NodeDocument.h"
#include "PointerEvent.h"
#include "PointerID.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

// Whether a simulated click acts like a click of the primary mouse button (e.g. the press action of assistive
// technologies), or is a click that no pointing device produced (e.g. keyboard activation or element.click()).
enum class SimulatedPointingDevice : bool { None, Mouse };

class SimulatedMouseEvent : public MouseEvent {
    WEBCORE_MAKE_GC_ALLOCATED(SimulatedMouseEvent);
public:
    static Ref<SimulatedMouseEvent> create(const AtomString& eventType, RefPtr<WindowProxy>&& view, RefPtr<Event>&& underlyingEvent, Element& target, SimulatedClickSource source, SimulatedPointingDevice device)
    {
        return adoptRef(*new SimulatedMouseEvent(eventType, WTF::move(view), WTF::move(underlyingEvent), target, source, device));
    }

private:
    SimulatedMouseEvent(
        const AtomString& eventType,
        RefPtr<WindowProxy>&& view,
        RefPtr<Event>&& underlyingEvent,
        Element& target,
        SimulatedClickSource source,
        SimulatedPointingDevice device
    )
        : MouseEvent(
            EventInterfaceType::MouseEvent,
            eventType,
            CanBubble::Yes,
            IsCancelable::Yes,
            IsComposed::Yes,
            underlyingEvent ? underlyingEvent->timeStamp() : MonotonicTime::now(),
            WTF::move(view),
            detailForDevice(device),
            { },
            { },
            0,
            0,
            modifiersFromUnderlyingEvent(underlyingEvent),
            MouseButton::Left,
            buttonsForDevice(eventType, device),
            nullptr,
            0,
            SyntheticClickType::NoTap,
            { },
            { },
            std::nullopt,
            IsSimulated::Yes,
            source == SimulatedClickSource::UserAgent ? IsTrusted::Yes : IsTrusted::No
        )
    {
        setUnderlyingEvent(underlyingEvent.get());

        if (RefPtr mouseEvent = dynamicDowncast<MouseEvent>(this->underlyingEvent())) {
            setScreenLocation(mouseEvent->screenLocation());
            initCoordinates(mouseEvent->clientLocation());
        } else if (source == SimulatedClickSource::UserAgent) {
            // If there is no underlying event, we only populate the coordinates for events coming
            // from the user agent (e.g. accessibility). For those coming from JavaScript (e.g.
            // (element.click()), the coordinates will be 0, similarly to Firefox and Chrome.
            // Note that the call to screenRect() causes a synchronous IPC with the UI process.
            setScreenLocation(target.screenRect().center());
            initCoordinates(target.boundingClientRect().center());
        }
    }

    static OptionSet<Modifier> modifiersFromUnderlyingEvent(const RefPtr<Event>& underlyingEvent)
    {
        RefPtr keyStateEvent = findEventWithKeyState(underlyingEvent.get());
        if (!keyStateEvent)
            return { };
        return keyStateEvent->modifierKeys();
    }

    NODELETE static int detailForDevice(SimulatedPointingDevice device)
    {
        // The click count of a single click. Pages commonly treat a click with a detail of 0 as one that no pointing device
        // produced, like keyboard activation.
        return device == SimulatedPointingDevice::Mouse ? 1 : 0;
    }

    static unsigned short buttonsForDevice(const AtomString& eventType, SimulatedPointingDevice device)
    {
        if (device == SimulatedPointingDevice::None)
            return 0;

        // The primary button is pressed from pointerdown and mousedown until pointerup and mouseup.
        auto& eventNames = WebCore::eventNames();
        return eventType == eventNames.pointerdownEvent || eventType == eventNames.mousedownEvent ? 1 : 0;
    }
};

WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(SimulatedMouseEvent, MouseEvent);

// https://www.w3.org/TR/pointerevents3/#pointerevent-interface
class SimulatedPointerEvent final : public PointerEvent {
    WEBCORE_MAKE_GC_ALLOCATED(SimulatedPointerEvent);
public:
    static Ref<SimulatedPointerEvent> create(const AtomString& type, const SimulatedMouseEvent& event, RefPtr<Event>&& underlyingEvent, Element& target, SimulatedClickSource source, SimulatedPointingDevice device)
    {
        return adoptRef(*new SimulatedPointerEvent(type, event, WTF::move(underlyingEvent), target, source, device));
    }

private:
    // If the device type cannot be detected by the user agent, then the value MUST be an empty string.
    static constexpr auto nonPointingDevicePointerType = ASCIILiteral { ""_s };

    // The pointerId value of -1 MUST be reserved and used to indicate events that were generated by something other than a pointing device.
    static constexpr auto nonPointingDevicePointerID = static_cast<PointerID>(-1);

    SimulatedPointerEvent(const AtomString& type, const SimulatedMouseEvent& event, RefPtr<Event>&& underlyingEvent, Element& target, SimulatedClickSource source, SimulatedPointingDevice device)
        : PointerEvent(
            type,
            MouseButton::Left,
            event,
            device == SimulatedPointingDevice::Mouse ? mousePointerID : nonPointingDevicePointerID,
            device == SimulatedPointingDevice::Mouse ? mousePointerEventType() : String { nonPointingDevicePointerType },
            PointerEvent::typeCanBubble(type),
            PointerEvent::typeIsCancelable(type),
            PointerEvent::typeIsComposed(type)
        )
    {
        setUnderlyingEvent(underlyingEvent.get());

        if (RefPtr pointerEvent = dynamicDowncast<PointerEvent>(this->underlyingEvent())) {
            setScreenLocation(pointerEvent->screenLocation());
            initCoordinates(pointerEvent->clientLocation());
        } else if (source == SimulatedClickSource::UserAgent) {
            // If there is no underlying event, we only populate the coordinates for events coming
            // from the user agent (e.g. accessibility). For those coming from JavaScript (e.g.
            // (element.click()), the coordinates will be 0, similarly to Firefox and Chrome.
            // Note that the call to screenRect() causes a synchronous IPC with the UI process.
            setScreenLocation(target.screenRect().center());
            initCoordinates(target.boundingClientRect().center());
        }
    }
};

WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(SimulatedPointerEvent, PointerEvent);

static void simulateMouseEvent(const AtomString& eventType, Element& element, Event* underlyingEvent, SimulatedClickSource source, SimulatedPointingDevice device)
{
    element.dispatchEvent(SimulatedMouseEvent::create(eventType, protect(element.document().windowProxy()).get(), underlyingEvent, element, source, device));
}

// Returns whether the event was canceled.
static bool simulatePointerEvent(const AtomString& eventType, Element& element, Event* underlyingEvent, SimulatedClickSource source, SimulatedPointingDevice device)
{
    Ref mouseEvent = SimulatedMouseEvent::create(eventType, protect(element.document().windowProxy()).get(), underlyingEvent, element, source, device);
    Ref pointerEvent = SimulatedPointerEvent::create(eventType, mouseEvent.get(), underlyingEvent, element, source, device);

    element.dispatchEvent(pointerEvent.get());
    return pointerEvent->defaultPrevented();
}

bool simulateClick(Element& element, Event* underlyingEvent, SimulatedClickMouseEventOptions mouseEventOptions, SimulatedClickVisualOptions visualOptions, SimulatedClickSource creationOptions)
{
    if (element.isDisabledFormControl())
        return false;

    static MainThreadNeverDestroyed<HashSet<Ref<Element>>> elementsDispatchingSimulatedClicks;
    if (!elementsDispatchingSimulatedClicks.get().add(element).isNewEntry)
        return false;

    // A simulated click with mouse down and up events (e.g. the press action of assistive technologies) acts as a
    // click of the primary mouse button, so dispatch the same events as one, like other browsers do. Pages commonly rely on
    // these, e.g. by acting on pointerdown rather than click, or by treating a click with a detail of 0 as keyboard activation.
    auto device = mouseEventOptions == SendMouseUpDownEvents ? SimulatedPointingDevice::Mouse : SimulatedPointingDevice::None;
    bool sendPointerEvents = device == SimulatedPointingDevice::Mouse && !SimulatedClickWithoutPointerEventsScope::isActive();

    auto& eventNames = WebCore::eventNames();
    // Canceling pointerdown prevents the compatibility mouse events, but not click.
    bool pointerDownWasCanceled = false;
    if (device == SimulatedPointingDevice::Mouse) {
        if (sendPointerEvents)
            pointerDownWasCanceled = simulatePointerEvent(eventNames.pointerdownEvent, element, underlyingEvent, creationOptions, device);
        if (!pointerDownWasCanceled)
            simulateMouseEvent(eventNames.mousedownEvent, element, underlyingEvent, creationOptions, device);
    }
    if (device == SimulatedPointingDevice::Mouse || visualOptions == ShowPressedLook)
        element.setActive(true);
    if (device == SimulatedPointingDevice::Mouse) {
        if (sendPointerEvents)
            simulatePointerEvent(eventNames.pointerupEvent, element, underlyingEvent, creationOptions, device);
        if (!pointerDownWasCanceled)
            simulateMouseEvent(eventNames.mouseupEvent, element, underlyingEvent, creationOptions, device);
    }
    element.setActive(false);

    simulatePointerEvent(eventNames.clickEvent, element, underlyingEvent, creationOptions, device);

    elementsDispatchingSimulatedClicks.get().remove(element);
    return true;
}

static unsigned simulatedClickWithoutPointerEventsScopeCount;

SimulatedClickWithoutPointerEventsScope::SimulatedClickWithoutPointerEventsScope()
{
    ASSERT(isMainThread());
    ++simulatedClickWithoutPointerEventsScopeCount;
}

SimulatedClickWithoutPointerEventsScope::~SimulatedClickWithoutPointerEventsScope()
{
    ASSERT(isMainThread());
    ASSERT(simulatedClickWithoutPointerEventsScopeCount);
    --simulatedClickWithoutPointerEventsScopeCount;
}

bool SimulatedClickWithoutPointerEventsScope::isActive()
{
    ASSERT(isMainThread());
    return simulatedClickWithoutPointerEventsScopeCount;
}

} // namespace WebCore
