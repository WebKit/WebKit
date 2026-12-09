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

#include <WebCore/GCObject.h>
#include <bit>
#include <cstdint>
#include <wtf/Compiler.h>

namespace JSC {
class JSCell;
}

namespace WebCore {

class ActiveDOMObject;
class AttachmentAssociatedElement;
class CanvasRenderingContext;
class CanvasRenderingContext2D;
class CanvasRenderingContext2DBase;
class EventTarget;
class FormAssociatedElement;
class FormListedElement;
class GPUBasedCanvasRenderingContext;
class GPUCanvasContext;
class ImageBitmapRenderingContext;
class ImageLoader;
class MediaTrackBase;
class OffscreenCanvasRenderingContext2D;
class PaintRenderingContext2D;
class PlaceholderRenderingContext;
class PopupMenuClient;
class ScriptElement;
class ScriptExecutionContext;
class ShadowRoot;
class TrackListBase;
class TreeScope;
class ValidatedFormListedElement;
class WebGL2RenderingContext;
class WebGLRenderingContext;
class WebGLRenderingContextBase;
class WindowProxy;

enum class GCMemberKind : uint8_t { GCAllocated, RefCounted, Dynamic };

WEBCORE_EXPORT JSC::JSCell* gcCellForGCObjectForPersistent(const GCObject&);

template<typename T> struct GCMemberTraits {
    static constexpr GCMemberKind kind = IsGCAllocated<T> ? GCMemberKind::GCAllocated : GCMemberKind::RefCounted;
    static void ref(T& object) { object.ref(); }
    static void deref(T& object) { object.deref(); }
};

template<> struct GCMemberTraits<GCObject> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    static JSC::JSCell* gcCellForGCObject(const GCObject& object) { return gcCellForGCObjectForPersistent(object); }
};

template<> struct GCMemberTraits<EventTarget> {
    static constexpr GCMemberKind kind = GCMemberKind::Dynamic;
    template<typename U = EventTarget> static bool isGCObject(const U& target) { return target.isGCAllocatedEventTarget(); }
    static JSC::JSCell* gcCellForGCObject(const EventTarget& target) { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&target) - 16); }
    WEBCORE_EXPORT static void ref(EventTarget&);
    WEBCORE_EXPORT static void deref(EventTarget&);
};

template<> struct GCMemberTraits<ScriptExecutionContext> {
    static constexpr GCMemberKind kind = GCMemberKind::Dynamic;
    WEBCORE_EXPORT static bool isGCObject(const ScriptExecutionContext&);
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const ScriptExecutionContext&);
    WEBCORE_EXPORT static void ref(ScriptExecutionContext&);
    WEBCORE_EXPORT static void deref(ScriptExecutionContext&);
};

template<> struct GCMemberTraits<WindowProxy> {
    static constexpr GCMemberKind kind = GCMemberKind::RefCounted;
    template<typename U = WindowProxy> static void ref(U& object) { object.ref(); }
    template<typename U = WindowProxy> static void deref(U& object) { object.deref(); }
};

#if ASSERT_ENABLED || !ASSERT_WITH_SECURITY_IMPLICATION_DISABLED
inline constexpr ptrdiff_t treeScopeOffsetInRoot = 104;
#else
inline constexpr ptrdiff_t treeScopeOffsetInRoot = 96;
#endif
template<> struct GCMemberTraits<TreeScope> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    static JSC::JSCell* gcCellForGCObject(const TreeScope& treeScope) { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&treeScope) - treeScopeOffsetInRoot - 16); }
};

template<> struct GCMemberTraits<ShadowRoot> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    template<typename U = ShadowRoot> static JSC::JSCell* gcCellForGCObject(const U& shadowRoot) { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(static_cast<const typename U::GCRootType*>(&shadowRoot)) - 16); }
};

template<> struct GCMemberTraits<MediaTrackBase> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    template<typename U = MediaTrackBase> static JSC::JSCell* gcCellForGCObject(const U& track) { return track.gcCellForTrack(); }
};

template<> struct GCMemberTraits<TrackListBase> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    static JSC::JSCell* gcCellForGCObject(const TrackListBase& list) { return std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(&list) - 16); }
};

template<> struct GCMemberTraits<ActiveDOMObject> {
    static constexpr GCMemberKind kind = GCMemberKind::Dynamic;
    WEBCORE_EXPORT static bool isGCObject(const ActiveDOMObject&);
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const ActiveDOMObject&);
    WEBCORE_EXPORT static void ref(ActiveDOMObject&);
    WEBCORE_EXPORT static void deref(ActiveDOMObject&);
};

template<> struct GCMemberTraits<PopupMenuClient> {
    static constexpr GCMemberKind kind = GCMemberKind::Dynamic;
    template<typename U = PopupMenuClient> static bool isGCObject(const U& client) { return !!client.gcCellForPopupMenuClient(); }
    template<typename U = PopupMenuClient> static JSC::JSCell* gcCellForGCObject(const U& client)
    {
        auto* cell = client.gcCellForPopupMenuClient();
        ASSERT(cell);
        return cell;
    }
    template<typename U = PopupMenuClient> static void ref(U& client)
    {
        ASSERT(!client.gcCellForPopupMenuClient());
        client.ref();
    }
    template<typename U = PopupMenuClient> static void deref(U& client)
    {
        ASSERT(!client.gcCellForPopupMenuClient());
        client.deref();
    }
};

template<> struct GCMemberTraits<ScriptElement> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const ScriptElement&);
};

template<> struct GCMemberTraits<FormAssociatedElement> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const FormAssociatedElement&);
};

template<> struct GCMemberTraits<FormListedElement> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const FormListedElement&);
};

template<> struct GCMemberTraits<ValidatedFormListedElement> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const ValidatedFormListedElement&);
};

template<> struct GCMemberTraits<AttachmentAssociatedElement> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const AttachmentAssociatedElement&);
};

template<> struct GCMemberTraits<ImageLoader> {
    static constexpr GCMemberKind kind = GCMemberKind::GCAllocated;
    WEBCORE_EXPORT static JSC::JSCell* gcCellForGCObject(const ImageLoader&);
};

WEBCORE_EXPORT bool isGCAllocatedCanvasRenderingContext(const CanvasRenderingContext&);
WEBCORE_EXPORT JSC::JSCell* gcCellForCanvasRenderingContext(const CanvasRenderingContext&);
WEBCORE_EXPORT void refNonGCCanvasRenderingContext(CanvasRenderingContext&);
WEBCORE_EXPORT void derefNonGCCanvasRenderingContext(CanvasRenderingContext&);

template<typename T> struct CanvasRenderingContextGCMemberTraits {
    static constexpr GCMemberKind kind = GCMemberKind::Dynamic;
    template<typename U = T> static bool isGCObject(const U& context) { return isGCAllocatedCanvasRenderingContext(context); }
    template<typename U = T> static JSC::JSCell* gcCellForGCObject(const U& context) { return gcCellForCanvasRenderingContext(context); }
    template<typename U = T> static void ref(U& context) { refNonGCCanvasRenderingContext(context); }
    template<typename U = T> static void deref(U& context) { derefNonGCCanvasRenderingContext(context); }
};

template<> struct GCMemberTraits<CanvasRenderingContext> : CanvasRenderingContextGCMemberTraits<CanvasRenderingContext> { };
template<> struct GCMemberTraits<GPUBasedCanvasRenderingContext> : CanvasRenderingContextGCMemberTraits<GPUBasedCanvasRenderingContext> { };
template<> struct GCMemberTraits<WebGLRenderingContextBase> : CanvasRenderingContextGCMemberTraits<WebGLRenderingContextBase> { };
template<> struct GCMemberTraits<WebGLRenderingContext> : CanvasRenderingContextGCMemberTraits<WebGLRenderingContext> { };
template<> struct GCMemberTraits<WebGL2RenderingContext> : CanvasRenderingContextGCMemberTraits<WebGL2RenderingContext> { };
template<> struct GCMemberTraits<GPUCanvasContext> : CanvasRenderingContextGCMemberTraits<GPUCanvasContext> { };
template<> struct GCMemberTraits<CanvasRenderingContext2DBase> : CanvasRenderingContextGCMemberTraits<CanvasRenderingContext2DBase> { };
template<> struct GCMemberTraits<CanvasRenderingContext2D> : CanvasRenderingContextGCMemberTraits<CanvasRenderingContext2D> { };
template<> struct GCMemberTraits<OffscreenCanvasRenderingContext2D> : CanvasRenderingContextGCMemberTraits<OffscreenCanvasRenderingContext2D> { };
template<> struct GCMemberTraits<PaintRenderingContext2D> : CanvasRenderingContextGCMemberTraits<PaintRenderingContext2D> { };
template<> struct GCMemberTraits<ImageBitmapRenderingContext> : CanvasRenderingContextGCMemberTraits<ImageBitmapRenderingContext> { };
template<> struct GCMemberTraits<PlaceholderRenderingContext> : CanvasRenderingContextGCMemberTraits<PlaceholderRenderingContext> { };

} // namespace WebCore
