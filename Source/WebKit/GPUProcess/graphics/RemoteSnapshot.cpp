/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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

#if ENABLE(GPU_PROCESS)
#include "RemoteSnapshot.h"

#include "DisplayListData.h"
#include "ImageBufferShareableBitmapBackend.h"
#include <WebCore/ImageBuffer.h>
#include <wtf/Borrow.h>
#include <wtf/RunLoop.h>
#include <wtf/TZoneMallocInlines.h>

#if PLATFORM(COCOA)
#include <WebCore/PDFDocumentBuffer.h>
#endif

#if HAVE(IOSURFACE)
#include "ImageBufferShareableMappedIOSurfaceBackend.h"
#endif

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(RemoteSnapshot);

Ref<RemoteSnapshot> RemoteSnapshot::create(std::optional<FrameIdentifier> rootFrameIdentifier)
{
    return adoptRef(*new RemoteSnapshot(rootFrameIdentifier));
}

RemoteSnapshot::RemoteSnapshot(std::optional<FrameIdentifier> rootFrameIdentifier)
    : m_rootFrameIdentifier(rootFrameIdentifier)
{
    if (!rootFrameIdentifier)
        return;
    Locker locker(m_lock);
    m_frames.add(*rootFrameIdentifier, Frame { });
    m_unresolvedFrames = 1;
}

RemoteSnapshot::~RemoteSnapshot() = default;

void RemoteSnapshot::addFrameReference(FrameIdentifier frameIdentifier)
{
    Locker locker(m_lock);
    // A frame painted more than once is referenced more than once, and is still only recorded once.
    // It is ok for setFrame or abandonFrame to win the race.
    if (m_frames.add(frameIdentifier, Frame { }).isNewEntry)
        m_unresolvedFrames++;
}

void RemoteSnapshot::resolveFrameWithLockHeld(Frame& frame)
{
    ASSERT(frame.isResolved());
    ASSERT(m_unresolvedFrames);
    m_unresolvedFrames--;
    dispatchCompletionHandlersIfComplete();
}

void RemoteSnapshot::setFrame(FrameIdentifier frameIdentifier, Ref<const DisplayList::DisplayList>&& displayList, SerialFunctionDispatcher& releaseDispatcher)
{
    Locker locker(m_lock);
    auto result = m_frames.add(frameIdentifier, Frame { });
    auto& frame = result.iterator->value;
    if (result.isNewEntry) {
        // Came in before it was referenced, so it was never counted as unresolved.
        frame.displayList = DisplayListAndReleaseDispatcher { WTF::move(displayList), releaseDispatcher };
        return;
    }
    // Abandoned because the process recording it went away after recording it. Either outcome is fine.
    if (frame.isAbandoned)
        return;
    // It is ok to addFrameReference to win the race. A frame is only asked to record once, so another
    // recording is dropped rather than replacing the first.
    if (frame.displayList)
        return;
    frame.displayList = DisplayListAndReleaseDispatcher { WTF::move(displayList), releaseDispatcher };
    resolveFrameWithLockHeld(frame);
}

void RemoteSnapshot::abandonFrame(FrameIdentifier frameIdentifier)
{
    Locker locker(m_lock);
    auto result = m_frames.add(frameIdentifier, Frame { .displayList = std::nullopt, .isAbandoned = true });
    if (result.isNewEntry)
        return;
    auto& frame = result.iterator->value;
    if (frame.isResolved())
        return;
    frame.isAbandoned = true;
    resolveFrameWithLockHeld(frame);
}

void RemoteSnapshot::setFrameOwner(FrameIdentifier frameIdentifier, ProcessIdentifier processIdentifier)
{
    Locker locker(m_lock);
    m_frameOwners.set(frameIdentifier, processIdentifier);
}

void RemoteSnapshot::abandonFramesOwnedBy(ProcessIdentifier processIdentifier)
{
    Vector<FrameIdentifier> frames;
    {
        Locker locker(m_lock);
        m_frameOwners.removeIf([&](auto& entry) {
            if (entry.value != processIdentifier)
                return false;
            frames.append(entry.key);
            return true;
        });
    }
    for (auto frameIdentifier : frames)
        abandonFrame(frameIdentifier);
}

void RemoteSnapshot::abandonUnresolvedFrames()
{
    Vector<FrameIdentifier> frames;
    {
        Locker locker(m_lock);
        for (auto& [frameIdentifier, frame] : borrow(m_frames)) {
            if (!frame.isResolved())
                frames.append(frameIdentifier);
        }
    }
    for (auto frameIdentifier : frames)
        abandonFrame(frameIdentifier);
}

FloatSize RemoteSnapshot::size() const
{
    Locker locker(m_lock);
    return m_size;
}

void RemoteSnapshot::setSize(const FloatSize& size)
{
    Locker locker(m_lock);
    m_size = size;
}

bool RemoteSnapshot::hasFailed() const
{
    Locker locker(m_lock);
    return hasFailedWithLockHeld();
}

bool RemoteSnapshot::hasFailedWithLockHeld() const
{
    if (m_hasFailed)
        return true;
    if (!m_rootFrameIdentifier)
        return false;
    auto iterator = m_frames.find(*m_rootFrameIdentifier);
    return iterator == m_frames.end() || iterator->value.isAbandoned;
}

void RemoteSnapshot::fail()
{
    Locker locker(m_lock);
    m_hasFailed = true;
    dispatchCompletionHandlersIfComplete();
}

bool RemoteSnapshot::isComplete() const
{
    Locker locker(m_lock);
    return isCompleteWithLockHeld();
}

void RemoteSnapshot::whenComplete(CompletionHandler<void(bool)>&& completionHandler)
{
    ASSERT(RunLoop::isMain());
    Locker locker(m_lock);
    m_completionHandlers.append(WTF::move(completionHandler));
    dispatchCompletionHandlersIfComplete();
}

bool RemoteSnapshot::isAwaited() const
{
    Locker locker(m_lock);
    return !m_completionHandlers.isEmpty();
}

void RemoteSnapshot::dispatchCompletionHandlersIfComplete()
{
    if (!isCompleteWithLockHeld() || m_completionHandlers.isEmpty())
        return;
    // Frames are resolved on the rendering backends' work queues. Dispatching even from the main thread keeps
    // the handlers in the order they were added.
    RunLoop::mainSingleton().dispatch([completionHandlers = std::exchange(m_completionHandlers, { }), success = !hasFailedWithLockHeld()] mutable {
        for (auto& completionHandler : borrow(completionHandlers))
            completionHandler(success);
    });
}

bool RemoteSnapshot::applyFrame(FrameIdentifier frameIdentifier, GraphicsContext& context) const
{
    RefPtr<const DisplayList::DisplayList> displayList;
    {
        Locker locker(m_lock);
        Borrow frames { m_frames };
        auto iterator = frames->find(frameIdentifier);
        if (iterator == frames->end())
            return false;
        if (iterator->value.isAbandoned)
            return true;
        if (iterator->value.displayList)
            displayList = iterator->value.displayList->displayList();
    }
    if (!displayList)
        return false;
    context.drawDisplayList(*displayList);
    return true;
}

RemoteSnapshot::DisplayListAndReleaseDispatcher::DisplayListAndReleaseDispatcher(Ref<const WebCore::DisplayList::DisplayList>&& displayList, SerialFunctionDispatcher& dispatcher)
    : m_displayList(WTF::move(displayList))
    , m_dispatcher(dispatcher)
{
}

RemoteSnapshot::DisplayListAndReleaseDispatcher::~DisplayListAndReleaseDispatcher()
{
    if (m_displayList)
        m_dispatcher->dispatch([displayList = WTF::move(m_displayList)]() mutable { });
}

#if PLATFORM(COCOA)

std::optional<RefPtr<SharedBuffer>> RemoteSnapshot::drawToPDF(const FloatSize& size, FrameIdentifier rootIdentifier)
{
    ASSERT(isComplete());
    auto buffer = PDFDocumentBuffer::create(size);
    if (!buffer)
        return nullptr;

    if (!applyFrame(rootIdentifier, buffer->context()))
        return std::nullopt;

    return buffer->takeData();
}

#endif

std::optional<DisplayListData> RemoteSnapshot::createDisplayListData(FrameIdentifier rootFrameIdentifier) const
{
    ASSERT(isComplete());
    RefPtr<const DisplayList::DisplayList> displayList;
    {
        Locker locker(m_lock);
        Borrow frames { m_frames };
        auto iterator = frames->find(rootFrameIdentifier);
        if (iterator != frames->end() && iterator->value.displayList)
            displayList = iterator->value.displayList->displayList();
    }
    if (!displayList)
        return std::nullopt;
    return DisplayListData::create(*displayList);
}

std::optional<ShareableBitmap::Handle> RemoteSnapshot::drawToBitmap(const FloatSize& size, FrameIdentifier rootFrameIdentifier)
{
    ASSERT(isComplete());
    RefPtr buffer = ImageBuffer::create<ImageBufferShareableBitmapBackend>(size, 1, ColorSpace::SRGB(), ImageBufferFormat { PixelFormat::BGRA8 }, RenderingPurpose::ShareableSnapshot, { });
    if (!buffer)
        return std::nullopt;

    if (!applyFrame(rootFrameIdentifier, buffer->context()))
        return std::nullopt;

    buffer->flushDrawingContext();

    auto* sharing = dynamicDowncast<ImageBufferBackendHandleSharing>(buffer->toBackendSharing());
    if (!sharing)
        return std::nullopt;

    auto handle = sharing->createBackendHandle(SharedMemory::Protection::ReadOnly);
    if (!handle || !std::holds_alternative<ShareableBitmap::Handle>(*handle))
        return std::nullopt;

    return std::get<ShareableBitmap::Handle>(WTF::move(*handle));
}

#if HAVE(IOSURFACE)

std::optional<ImageBufferBackendHandle> RemoteSnapshot::drawToIOSurface(const FloatSize& size, float scale, const ColorSpace& colorSpace, FrameIdentifier rootFrameIdentifier, const ProcessIdentity& resourceOwner, bool useIOSurfaceWebKitBehavior)
{
    ASSERT(isComplete());
    ImageBufferCreationContext creationContext;
    creationContext.resourceOwner = resourceOwner;
    creationContext.useIOSurfaceWebKitBehavior = useIOSurfaceWebKitBehavior;
    RefPtr buffer = ImageBuffer::create<ImageBufferShareableMappedIOSurfaceBackend>(size, scale, colorSpace, ImageBufferFormat { PixelFormat::BGRA8 }, RenderingPurpose::Snapshot, creationContext);
    if (!buffer)
        return std::nullopt;

    if (!applyFrame(rootFrameIdentifier, buffer->context()))
        return std::nullopt;

    buffer->flushDrawingContext();

    auto* surface = buffer->surface();
    if (!surface)
        return std::nullopt;

    return ImageBufferBackendHandle { surface->createSendRight() };
}

#endif

}

#endif
