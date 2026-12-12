/*
 *  Copyright (C) 1999-2001 Harri Porten (porten@kde.org)
 *  Copyright (C) 2001 Peter Kelly (pmk@post.com)
 *  Copyright (C) 2006-2025 Apple Inc. All rights reserved.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "config.h"
#include "WindowProxy.h"

#include "CommonVM.h"
#include "ContentSecurityPolicy.h"
#include "DOMWrapperWorld.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "FrameConsoleClient.h"
#include "FrameLoader.h"
#include "GarbageCollectionController.h"
#include "InspectorInstrumentation.h"
#include "JSDOMWindowBase.h"
#include "JSWindowProxy.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "Page.h"
#include "PageGroup.h"
#include "RemoteFrame.h"
#include "ScriptController.h"
#include "SecurityOrigin.h"
#include "runtime_root.h"
#include <JavaScriptCore/JSGlobalObjectInlines.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/StrongInlines.h>
#include <JavaScriptCore/WeakGCMapInlines.h>
#include <wtf/Borrow.h>
#include <wtf/MemoryPressureHandler.h>
#include <wtf/TZoneMallocInlines.h>

#if ENABLE(WEBDRIVER_BIDI)
#include "AutomationInstrumentation.h"
#endif

namespace WebCore {

using namespace JSC;

static void collectGarbageAfterWindowProxyDestruction()
{
    // Make sure to GC Extra Soon(tm) during memory pressure conditions
    // to soften high peaks of memory usage during navigation.
    if (MemoryPressureHandler::singleton().isUnderMemoryPressure()) {
        // NOTE: We do the collection on next runloop to ensure that there's no pointer
        //       to the window object on the stack.
        GarbageCollectionController::singleton().garbageCollectOnNextRunLoop();
    } else
        GarbageCollectionController::singleton().garbageCollectSoon();
}

WTF_MAKE_TZONE_ALLOCATED_IMPL(WindowProxy);

WindowProxy::WindowProxy(Frame& frame)
    : m_frame(frame)
{
}

Ref<WindowProxy> WindowProxy::create(Frame& frame)
{
    return adoptRef(*new WindowProxy(frame));
}

WindowProxy::~WindowProxy()
{
    ASSERT(!m_frame);
    ASSERT(m_jsWindowProxies.isEmpty());
}

Frame* WindowProxy::frame() const
{
    return m_frame;
}

void WindowProxy::detachFromFrame()
{
    ASSERT(m_frame);

    // Save frame reference before nullifying for realm destruction notifications.
    RefPtr<Frame> frameBeingDetached = m_frame.get();
    m_frame = nullptr;

    // It's likely that destroying proxies will create a lot of garbage.
    if (!m_jsWindowProxies.isEmpty()) {
        do {
            RefPtr<DOMWrapperWorld> world;
            {
                Borrow jsWindowProxies { m_jsWindowProxies };
                auto it = jsWindowProxies->begin();
                it->value->window()->setConsoleClient(nullptr);
                world = it->key.ptr();
            }
            destroyJSWindowProxy(*world, frameBeingDetached.get());
        } while (!m_jsWindowProxies.isEmpty());
        collectGarbageAfterWindowProxyDestruction();
    }
}

void WindowProxy::replaceFrame(Frame& frame)
{
    ASSERT(m_frame);
    m_frame = frame;
    setDOMWindow(protect(frame.window()).get());
}

void WindowProxy::destroyJSWindowProxy(DOMWrapperWorld& world, Frame* frameForNotification)
{
    ASSERT(m_jsWindowProxies.contains(&world));
    JSLockHolder lock(world.vm());
    Ref protectedWorld { world };
    Strong<JSWindowProxy> jsWindowProxy;
    if (auto iterator = m_jsWindowProxies.find(&world); iterator != m_jsWindowProxies.end()) {
        jsWindowProxy.swap(iterator->value);
        m_jsWindowProxies.remove(iterator);
    }

    world.didDestroyWindowProxy(this);

    if (jsWindowProxy) {
        // Only notify Inspector while m_frame is still attached; during Frame::~Frame() -> detachFromFrame(),
        // LocalFrame and its FrameInspectorController have already been destroyed.
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(m_frame)) {
            if (auto* globalObject = jsWindowProxy->window())
                InspectorInstrumentation::willDestroyJSWindowProxy(*localFrame, *globalObject);
        }
#if ENABLE(WEBDRIVER_BIDI)
        // Notify about realm destruction for automation.
        // Use frameForNotification if provided (during detachment), otherwise use m_frame.
        if (RefPtr frame = frameForNotification ? frameForNotification : m_frame.get()) {
            if (RefPtr localFrame = dynamicDowncast<LocalFrame>(*frame))
                AutomationInstrumentation::scriptRealmDestroyed(*localFrame, protect(jsWindowProxy->wrapped()), world);
        }
#else
        UNUSED_PARAM(frameForNotification);
#endif
    }
}

JSWindowProxy& WindowProxy::createJSWindowProxy(DOMWrapperWorld& world)
{
    ASSERT(m_frame);

    ASSERT(!m_jsWindowProxies.contains(&world));
    ASSERT(protect(m_frame)->window());

    VM& vm = world.vm();

    Strong<JSWindowProxy> jsWindowProxy(vm, &JSWindowProxy::create(vm, *protect(protect(m_frame)->window()).get(), world));
    m_jsWindowProxies.add(world, jsWindowProxy);
    world.didCreateWindowProxy(this);

#if ENABLE(WEBDRIVER_BIDI)
    // Notify about realm creation for automation. The window's realm may have been reported already, before its JS global
    // object existed.
    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(*m_frame))
        AutomationInstrumentation::scriptRealmCreated(*localFrame, protect(jsWindowProxy->wrapped()), world);
#endif

    return *jsWindowProxy.get();
}

Vector<JSC::Strong<JSWindowProxy>> WindowProxy::jsWindowProxiesAsVector() const
{
    return copyToVector(m_jsWindowProxies.values());
}

JSDOMGlobalObject* WindowProxy::globalObject(DOMWrapperWorld& world)
{
    if (auto* windowProxy = jsWindowProxy(world))
        return windowProxy->window();
    return nullptr;
}

JSWindowProxy& WindowProxy::createJSWindowProxyWithInitializedScript(DOMWrapperWorld& world)
{
    ASSERT(m_frame);

    JSLockHolder lock(world.vm());
    auto& windowProxy = createJSWindowProxy(world);
    if (RefPtr localFrame = dynamicDowncast<LocalFrame>(*m_frame))
        protect(localFrame->script())->initScriptForWindowProxy(windowProxy);
    return windowProxy;
}

void WindowProxy::clearJSWindowProxiesNotMatchingDOMWindow(DOMWindow* newDOMWindow, bool goingIntoBackForwardCache)
{
    if (m_jsWindowProxies.isEmpty())
        return;

    JSLockHolder lock(commonVM());

    for (auto& windowProxy : jsWindowProxiesAsVector()) {
        if (&windowProxy->wrapped() == newDOMWindow)
            continue;

        // Clear the debugger and console from the current window before setting the new window.
        windowProxy->attachDebugger(nullptr);
        windowProxy->window()->setConsoleClient(nullptr);
        if (auto* jsDOMWindow = dynamicDowncast<JSDOMWindowBase>(windowProxy->window()))
            jsDOMWindow->willRemoveFromWindowProxy();
    }

    // It's likely that resetting our windows created a lot of garbage, unless
    // it went in a back/forward cache.
    if (!goingIntoBackForwardCache)
        collectGarbageAfterWindowProxyDestruction();
}

void WindowProxy::setDOMWindow(DOMWindow* newDOMWindow)
{
    ASSERT(newDOMWindow);
    ASSERT(m_frame);

    if (m_jsWindowProxies.isEmpty())
        return;

    JSLockHolder lock(commonVM());

    for (auto& windowProxy : jsWindowProxiesAsVector()) {
        if (&windowProxy->wrapped() == newDOMWindow)
            continue;

        // A retired world only kept its JSWindowProxy for the event listeners it registered on the previous document.
        if (windowProxy->world().isRetired()) {
            destroyJSWindowProxy(protect(windowProxy->world()));
            continue;
        }

#if ENABLE(WEBDRIVER_BIDI)
        Ref oldWindow = windowProxy->wrapped();
#endif
        windowProxy->setWindow(*newDOMWindow);

#if ENABLE(WEBDRIVER_BIDI)
        // Navigations reuse the JSWindowProxy with a new DOMWindow, which means a new realm.
        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(m_frame)) {
            Ref world = windowProxy->world();
            AutomationInstrumentation::scriptRealmDestroyed(*localFrame, oldWindow, world);
            AutomationInstrumentation::scriptRealmCreated(*localFrame, *newDOMWindow, world);
        }
#endif

        if (RefPtr localFrame = dynamicDowncast<LocalFrame>(m_frame)) {
            CheckedRef scriptController = localFrame->script();

            // ScriptController's m_cacheableBindingRootObject persists between page navigations
            // so needs to know about the new JSDOMWindow.
            if (RefPtr cacheableBindingRootObject = scriptController->existingCacheableBindingRootObject())
                cacheableBindingRootObject->updateGlobalObject(windowProxy->window());

            windowProxy->window()->setConsoleClient(localFrame->console());

            // Apply the document's CSP state to the new JSDOMWindow created by setWindow().
            if (RefPtr document = localFrame->document()) {
                if (CheckedPtr csp = document->contentSecurityPolicy())
                    csp->didCreateWindowProxy(*windowProxy.get());
            }
        }

        RefPtr page = m_frame->page();
        windowProxy->attachDebugger(page ? page->debugger() : nullptr);
        if (page)
            windowProxy->window()->setProfileGroup(page->group().identifier());
    }
}

void WindowProxy::attachDebugger(JSC::Debugger* debugger)
{
    for (auto& windowProxy : borrow(m_jsWindowProxies).values())
        windowProxy->attachDebugger(debugger);
}

DOMWindow* WindowProxy::window() const
{
    RefPtr frame = m_frame.get();
    return frame ? frame->window() : nullptr;
}

JSWindowProxy* WindowProxy::existingJSWindowProxy(DOMWrapperWorld& world) const
{
    return m_jsWindowProxies.get(&world).get();
}

JSWindowProxy* WindowProxy::jsWindowProxy(DOMWrapperWorld& world)
{
    if (!m_frame)
        return nullptr;

    if (auto* existingProxy = existingJSWindowProxy(world))
        return existingProxy;

    // Creating a JSWindowProxy for a retired world would bring its execution context back.
    if (world.isRetired())
        return nullptr;

    return &createJSWindowProxyWithInitializedScript(world);
}

} // namespace WebCore
