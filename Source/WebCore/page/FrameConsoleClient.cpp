/*
 * Copyright (C) 2013-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "FrameConsoleClient.h"

#include "CachedImage.h"
#include "CanvasRenderingContext2D.h"
#include "Chrome.h"
#include "ChromeClient.h"
#include "ComposedTreeAncestorIterator.h"
#include "DefaultSizing.h"
#include "Document.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "DrawableImage.h"
#include "ElementChildIteratorInlines.h"
#include "Frame.h"
#include "FrameInlines.h"
#include "FrameSnapshotting.h"
#include "HTMLCanvasElement.h"
#include "HTMLImageElement.h"
#include "HTMLPictureElement.h"
#include "HTMLVideoElement.h"
#include "Image.h"
#include "ImageBitmap.h"
#include "ImageBitmapRenderingContext.h"
#include "ImageBuffer.h"
#include "ImageData.h"
#include "ImageUtilities.h"
#include "InspectorBackendClient.h"
#include "InspectorCanvas.h"
#include "InspectorInstrumentation.h"
#include "IntRect.h"
#include "JSCanvasRenderingContext2D.h"
#include "JSDOMGlobalObject.h"
#include "JSDOMRectReadOnly.h"
#include "JSExecState.h"
#include "JSHTMLCanvasElement.h"
#include "JSImageBitmap.h"
#include "JSImageBitmapRenderingContext.h"
#include "JSImageData.h"
#include "JSNode.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "Node.h"
#include "PageInspectorController.h"
#include "RemoteFrame.h"
#include "RenderObject.h"
#include "ScriptableDocumentParser.h"
#include "Settings.h"
#include "StringCallback.h"
#include <JavaScriptCore/ConsoleMessage.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/ScriptArguments.h>
#include <JavaScriptCore/ScriptCallStack.h>
#include <JavaScriptCore/ScriptCallStackFactory.h>
#include <JavaScriptCore/StrongInlines.h>
#include <wtf/Borrow.h>
#include <wtf/Stopwatch.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/WTFString.h>

#if ENABLE(OFFSCREEN_CANVAS)
#include "JSOffscreenCanvas.h"
#include "JSOffscreenCanvasRenderingContext2D.h"
#include "OffscreenCanvas.h"
#include "OffscreenCanvasRenderingContext2D.h"
#endif

#if ENABLE(WEBGL)
#include "JSWebGL2RenderingContext.h"
#include "JSWebGLRenderingContext.h"
#include "WebGL2RenderingContext.h"
#include "WebGLRenderingContext.h"
#endif

#if ENABLE(WEBDRIVER_BIDI)
#include "AutomationInstrumentation.h"
#endif

#if ENABLE(WEBGPU)
#include "JSGPUDevice.h"
#endif

namespace WebCore {
using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(FrameConsoleClient);

FrameConsoleClient::FrameConsoleClient(LocalFrame& frame)
    : m_frame(frame)
{
}

FrameConsoleClient::~FrameConsoleClient() = default;

static int muteCount = 0;
static bool printExceptions = false;

bool FrameConsoleClient::shouldPrintExceptions()
{
    return printExceptions;
}

void FrameConsoleClient::setShouldPrintExceptions(bool print)
{
    printExceptions = print;
}

void FrameConsoleClient::mute()
{
    muteCount++;
}

void FrameConsoleClient::unmute()
{
    ASSERT(muteCount > 0);
    muteCount--;
}

void FrameConsoleClient::logMessageToSystemConsole(const Inspector::ConsoleMessage& consoleMessage)
{
    if (consoleMessage.type() == MessageType::Image) {
        RefPtr arguments = consoleMessage.arguments();
        ConsoleClient::printConsoleMessageWithArguments(consoleMessage.source(), consoleMessage.type(), consoleMessage.level(), arguments->globalObject(), *arguments);
        return;
    }
    ConsoleClient::printConsoleMessage(consoleMessage.source(), consoleMessage.type(), consoleMessage.level(), consoleMessage.toString(), consoleMessage.url(), consoleMessage.line(), consoleMessage.column());
}

void FrameConsoleClient::addMessage(std::unique_ptr<Inspector::ConsoleMessage>&& consoleMessage)
{
    Ref frame = m_frame;
    if (!reportMessageOutsideInspector(consoleMessage))
        return;

    InspectorInstrumentation::addMessageToConsole(frame.get(), WTF::move(consoleMessage));
}

bool FrameConsoleClient::reportMessageOutsideInspector(const std::unique_ptr<Inspector::ConsoleMessage>& consoleMessage)
{
    Ref frame = m_frame.get();
    RefPtr page = frame->page();
    if (!page)
        return false;

    if (!page->usesEphemeralSession()) {
        String message;
        std::span<const String> additionalArguments;
        Vector<String> messageArgumentsVector;
        if (consoleMessage->type() == MessageType::Image) {
            messageArgumentsVector = RefPtr { consoleMessage->arguments() }->getArgumentsAsStrings();
            if (!messageArgumentsVector.isEmpty()) {
                message = borrow(messageArgumentsVector)->first();
                additionalArguments = messageArgumentsVector.subspan(1);
            }
        } else
            message = consoleMessage->message();

        page->chrome().client().addMessageToConsole(consoleMessage->source(), consoleMessage->level(), message, consoleMessage->line(), consoleMessage->column(), consoleMessage->url());

        if (RefPtr consoleMessageListener = page->consoleMessageListenerForTesting())
            consoleMessageListener->invoke(message);

        if (page->settings().logsPageMessagesToSystemConsoleEnabled() || shouldPrintExceptions()) [[unlikely]]
            logMessageToSystemConsole(*consoleMessage);
    }

#if ENABLE(WEBDRIVER_BIDI)
    AutomationInstrumentation::addMessageToConsole(frame->frameID(), consoleMessage);
#endif
    return true;
}

void FrameConsoleClient::addMessage(MessageSource source, MessageLevel level, const String& message, unsigned long requestIdentifier, Document* document)
{
    String url;
    unsigned line = 0;
    unsigned column = 0;
    if (document)
        document->getParserLocation(url, line, column);

    addMessage(source, level, message, url, line, column, nullptr, JSExecState::currentState(), requestIdentifier);
}

void FrameConsoleClient::addMessage(MessageSource source, MessageLevel level, const String& message, Ref<ScriptCallStack>&& callStack)
{
    addMessage(source, level, message, String(), 0, 0, WTF::move(callStack), 0);
}

void FrameConsoleClient::addMessage(MessageSource source, MessageLevel level, const String& messageText, const String& suggestedURL, unsigned suggestedLineNumber, unsigned suggestedColumnNumber, RefPtr<ScriptCallStack>&& callStack, JSC::JSGlobalObject* lexicalGlobalObject, unsigned long requestIdentifier)
{
    if (muteCount && source != MessageSource::ConsoleAPI)
        return;

    std::unique_ptr<Inspector::ConsoleMessage> message;

    if (callStack)
        message = makeUnique<Inspector::ConsoleMessage>(source, MessageType::Log, level, messageText, callStack.releaseNonNull(), requestIdentifier);
    else
        message = makeUnique<Inspector::ConsoleMessage>(source, MessageType::Log, level, messageText, suggestedURL, suggestedLineNumber, suggestedColumnNumber, lexicalGlobalObject, requestIdentifier);

    addMessage(WTF::move(message));
}

void FrameConsoleClient::messageWithTypeAndLevel(MessageType type, MessageLevel level, JSC::JSGlobalObject* lexicalGlobalObject, Ref<Inspector::ScriptArguments>&& argumentsMoveIn)
{
    Ref arguments = WTF::move(argumentsMoveIn);
    String messageText;
    bool messageIsFirstArgument = arguments->getFirstArgumentAsString(messageText);

    auto message = makeUnique<Inspector::ConsoleMessage>(MessageSource::ConsoleAPI, type, level, messageText, arguments.copyRef(), lexicalGlobalObject);
    message->setMessageIsFirstArgument(messageIsFirstArgument);

    auto url = message->url();
    auto lineNumber = message->line();
    auto columnNumber = message->column();

    auto* domGlobalObject = dynamicDowncast<JSDOMGlobalObject>(lexicalGlobalObject);
    if (level == MessageLevel::Error && domGlobalObject && domGlobalObject->hasScriptErrorCallbacks())
        domGlobalObject->invokeScriptErrorCallbacks(messageText, url, lineNumber, columnNumber);

    // Automation runs script, which can remove the frame and this client with it.
    Ref frame = m_frame;

#if ENABLE(WEBDRIVER_BIDI)
    AutomationInstrumentation::addMessageToConsole(frame->frameID(), message);
#endif

    InspectorInstrumentation::addMessageToConsole(frame.get(), WTF::move(message));

    RefPtr page = frame->page();
    if (!page)
        return;

    if (page->usesEphemeralSession())
        return;

    if (arguments->argumentCount()) {
        page->chrome().client().addMessageToConsole(MessageSource::ConsoleAPI, level, messageText, lineNumber, columnNumber, url);

        if (RefPtr consoleMessageListener = page->consoleMessageListenerForTesting())
            consoleMessageListener->invoke(messageText);
    }

    if (page->settings().logsPageMessagesToSystemConsoleEnabled() || FrameConsoleClient::shouldPrintExceptions())
        ConsoleClient::printConsoleMessageWithArguments(MessageSource::ConsoleAPI, type, level, lexicalGlobalObject, WTF::move(arguments));
}

// FIXME: WebDriver BiDi's log.entryAdded should report count(), countReset(), time(), timeLog() and timeEnd() too. Their
// counters and timers only exist in Web Inspector's console agent, which only runs when developer extras are enabled.
void FrameConsoleClient::count(JSC::JSGlobalObject* lexicalGlobalObject, const String& label)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::consoleCount(frame.get(), lexicalGlobalObject, label);
}

void FrameConsoleClient::countReset(JSC::JSGlobalObject* lexicalGlobalObject, const String& label)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::consoleCountReset(frame.get(), lexicalGlobalObject, label);
}

void FrameConsoleClient::profile(JSC::JSGlobalObject*, const String& title)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::startProfiling(frame.get(), title);
}

void FrameConsoleClient::profileEnd(JSC::JSGlobalObject*, const String& title)
{
    Ref frame = m_frame.get();
    // FIXME: <https://webkit.org/b/153499> Web Inspector: console.profile should use the new Sampling Profiler
    InspectorInstrumentation::stopProfiling(frame.get(), title);
}

void FrameConsoleClient::takeHeapSnapshot(JSC::JSGlobalObject*, const String& title)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::takeHeapSnapshot(frame.get(), title);
}

void FrameConsoleClient::time(JSC::JSGlobalObject* lexicalGlobalObject, const String& label)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::startConsoleTiming(frame.get(), lexicalGlobalObject, label);
}

void FrameConsoleClient::timeLog(JSC::JSGlobalObject* lexicalGlobalObject, const String& label, Ref<ScriptArguments>&& arguments)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::logConsoleTiming(frame.get(), lexicalGlobalObject, label, WTF::move(arguments));
}

void FrameConsoleClient::timeEnd(JSC::JSGlobalObject* lexicalGlobalObject, const String& label)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::stopConsoleTiming(frame.get(), lexicalGlobalObject, label);
}

void FrameConsoleClient::timeStamp(JSC::JSGlobalObject*, Ref<ScriptArguments>&& arguments)
{
    Ref frame = m_frame.get();
    InspectorInstrumentation::consoleTimeStamp(frame.get(), WTF::move(arguments));
}

NODELETE static JSC::JSObject* objectArgumentAt(ScriptArguments& arguments, unsigned index)
{
    return arguments.argumentCount() > index ? arguments.argumentAt(index).getObject() : nullptr;
}

static RefPtr<CanvasRenderingContext> canvasRenderingContext(JSC::VM& vm, JSC::JSValue target)
{
    if (RefPtr canvas = JSHTMLCanvasElement::toWrapped(vm, target))
        return canvas->renderingContext();
#if ENABLE(OFFSCREEN_CANVAS)
    if (RefPtr canvas = JSOffscreenCanvas::toWrapped(vm, target))
        return canvas->renderingContext();
    if (RefPtr context = JSOffscreenCanvasRenderingContext2D::toWrapped(vm, target))
        return context;
#endif
    if (RefPtr context = JSCanvasRenderingContext2D::toWrapped(vm, target))
        return context;
    if (RefPtr context = JSImageBitmapRenderingContext::toWrapped(vm, target))
        return context;
#if ENABLE(WEBGL)
    if (RefPtr context = JSWebGLRenderingContext::toWrapped(vm, target))
        return context;
    if (RefPtr context = JSWebGL2RenderingContext::toWrapped(vm, target))
        return context;
#endif
    return nullptr;
}

void FrameConsoleClient::record(JSC::JSGlobalObject* lexicalGlobalObject, Ref<ScriptArguments>&& arguments)
{
    if (!InspectorInstrumentation::hasFrontends()) [[likely]]
        return;

    if (auto* target = objectArgumentAt(arguments, 0)) {
        JSC::VM& vm = lexicalGlobalObject->vm();
        if (RefPtr context = canvasRenderingContext(vm, target))
            InspectorInstrumentation::consoleStartRecordingCanvas(*context, *lexicalGlobalObject, objectArgumentAt(arguments, 1));
#if ENABLE(WEBGPU)
        else if (RefPtr device = JSGPUDevice::toWrapped(vm, target))
            InspectorInstrumentation::consoleStartRecordingCanvas(*device, *lexicalGlobalObject, objectArgumentAt(arguments, 1));
#endif
    }
}

void FrameConsoleClient::recordEnd(JSC::JSGlobalObject* lexicalGlobalObject, Ref<ScriptArguments>&& arguments)
{
    if (!InspectorInstrumentation::hasFrontends()) [[likely]]
        return;

    if (auto* target = objectArgumentAt(arguments, 0)) {
        JSC::VM& vm = lexicalGlobalObject->vm();
        if (RefPtr context = canvasRenderingContext(vm, target))
            InspectorInstrumentation::consoleStopRecordingCanvas(*context);
#if ENABLE(WEBGPU)
        else if (RefPtr device = JSGPUDevice::toWrapped(vm, target))
            InspectorInstrumentation::consoleStopRecordingCanvas(*device);
#endif
    }
}

// Under Site Isolation this process cannot paint frames that other processes host. Then the client takes
// the screenshot of the page instead, so that no WebContent process receives another site's pixels.
static bool shouldTakeScreenshotInClient(const LocalFrame& frame)
{
    RefPtr page = frame.page();
    auto* client = page ? page->inspectorController().inspectorBackendClient() : nullptr;
    if (!client || !client->canTakeConsoleScreenshot())
        return false;

    Ref settings = page->settings();
    if (!settings->siteIsolationEnabled() || !settings->remoteSnapshottingEnabled())
        return false;

    for (RefPtr pageFrame = &page->mainFrame(); pageFrame; pageFrame = pageFrame->tree().traverseNext()) {
        if (is<RemoteFrame>(*pageFrame))
            return true;
    }
    return false;
}

// Whether the node has frames of other processes inside it, which this process cannot paint.
static bool containsFramesInOtherProcesses(const Node& node)
{
    if (!node.isConnected())
        return false;

    RefPtr nodeFrame = node.document().frame();
    if (!nodeFrame)
        return false;

    for (RefPtr frame = nodeFrame->tree().traverseNext(nodeFrame.get()); frame; frame = frame->tree().traverseNext(nodeFrame.get())) {
        // The frames below a frame of another process are not in this process's documents. That frame is enough.
        if (!is<RemoteFrame>(*frame) || !is<LocalFrame>(frame->tree().parent()))
            continue;

        // Find the frame's owner, or the owner of a frame that contains it, in the node's document.
        RefPtr<Element> owner = frame->ownerElement();
        while (owner && &owner->document() != &node.document())
            owner = owner->document().ownerElement();
        if (!owner)
            continue;

        if (is<Document>(node) || owner.get() == &node)
            return true;

        for (auto& ancestor : composedTreeAncestors(*owner)) {
            if (&ancestor == &node)
                return true;
        }
    }
    return false;
}

static bool canSnapshotNodeInClient(Node& node)
{
    RefPtr nodeFrame = node.document().frame();
    RefPtr page = nodeFrame ? nodeFrame->page() : nullptr;
    RefPtr frameView = nodeFrame ? nodeFrame->view() : nullptr;
    if (!page || !frameView)
        return false;

    frameView->updateLayoutAndStyleIfNeededRecursive();

    IntRect paintingRect;
    if (CheckedPtr renderer = node.renderer()) {
        LayoutRect elementRect;
        paintingRect = snappedIntRect(renderer->subtreePaintRootRect(elementRect, RenderObject::RespectTransforms::Yes));
    }
    if (paintingRect.isEmpty())
        return false;

    float scaleFactor = page->deviceScaleFactor() * (page->delegatesScaling() ? page->pageScaleFactor() : 1);
    auto bitmapSize = calculateImageBufferBackendSize(paintingRect.size(), scaleFactor);
    return !bitmapSize.isEmpty() && !ImageBuffer::sizeNeedsClamping(FloatSize { bitmapSize });
}

void FrameConsoleClient::addScreenshotMessageForClientToSend(std::unique_ptr<Inspector::ConsoleMessage>&& consoleMessage, const std::optional<IntRect>& rect, Node* node)
{
    Ref frame = m_frame;
    if (!reportMessageOutsideInspector(consoleMessage))
        return;

    auto message = InspectorInstrumentation::addMessageToConsoleForClientToSend(frame.get(), WTF::move(consoleMessage));
    if (message.isNull())
        return;

    RefPtr page = frame->page();
    auto* client = page ? page->inspectorController().inspectorBackendClient() : nullptr;
    if (!client)
        return;

    if (node)
        client->takeConsoleScreenshotOfNode(frame->frameID(), *node, message);
    else
        client->takeConsoleScreenshot(frame->frameID(), rect, message);
}

// A DOMRect is in the page's coordinates, that is the main frame's document coordinates, from any frame.
// Without frames of other processes, the main frame is the frame's local root, which paints the snapshot.
// Otherwise the client takes it, and also takes the snapshot of a node with frames of other processes inside it.
void FrameConsoleClient::screenshot(JSC::JSGlobalObject* lexicalGlobalObject, Ref<ScriptArguments>&& arguments)
{
    JSC::VM& vm = lexicalGlobalObject->vm();
    String dataURL;
    JSC::JSValue target;

    auto timestamp = WallTime::now();

    bool canTakeScreenshotInClient = false;
    if (InspectorInstrumentation::hasFrontends()) [[unlikely]]
        canTakeScreenshotInClient = shouldTakeScreenshotInClient(protect(m_frame));
    bool takesScreenshotInClient = false;
    std::optional<IntRect> clientScreenshotRect;
    RefPtr<Node> clientScreenshotNode;

    if (arguments->argumentCount()) {
        auto possibleTarget = arguments->argumentAt(0);

        if (RefPtr node = JSNode::toWrapped(vm, possibleTarget)) {
            target = possibleTarget;
            if (InspectorInstrumentation::hasFrontends()) [[unlikely]] {
                RefPtr<ImageBuffer> snapshot;

                // Only try to do something special for subclasses of Node if they're detached from the DOM tree.
                if (!node->document().contains(*node)) {
                    auto snapshotImageElement = [&snapshot] (HTMLImageElement& imageElement) {
                        auto drawableImage = imageElement.drawableImageForSourceImage(DefaultSizing { });
                        if (!drawableImage || !protect(drawableImage->image)->hasSomethingToDraw())
                            return;
                        auto size = drawableImage->descriptor.concreteObjectSize.size();
                        if (size.isEmpty())
                            return;
                        snapshot = ImageBuffer::create(size, RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, /* scale */ 1, ColorSpace::SRGB(), PixelFormat::BGRA8);
                        if (!snapshot)
                            return;
                        protect(drawableImage->image)->draw(snapshot->context(), drawableImage->descriptor);
                    };

                    if (RefPtr imgElement = dynamicDowncast<HTMLImageElement>(node))
                        snapshotImageElement(*imgElement);
                    else if (RefPtr pictureElement = dynamicDowncast<HTMLPictureElement>(node)) {
                        if (RefPtr firstImage = childrenOfType<HTMLImageElement>(*pictureElement).first())
                            snapshotImageElement(*firstImage);
                    }
#if ENABLE(VIDEO)
                    else if (RefPtr videoElement = dynamicDowncast<HTMLVideoElement>(node)) {
                        unsigned videoWidth = videoElement->videoWidth();
                        unsigned videoHeight = videoElement->videoHeight();
                        snapshot = ImageBuffer::create(FloatSize(videoWidth, videoHeight), RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, /* scale */ 1, ColorSpace::SRGB(), PixelFormat::BGRA8);
                        videoElement->paintCurrentFrameInContext(snapshot->context(), FloatRect(0, 0, videoWidth, videoHeight));
                    }
#endif
                    else if (RefPtr canvasElement = dynamicDowncast<HTMLCanvasElement>(node)) {
                        if (RefPtr canvasRenderingContext = canvasElement->renderingContext()) {
                            if (auto result = InspectorCanvas::getContentAsDataURL(*canvasRenderingContext))
                                dataURL = result.value();
                        }
                    }
                }

                if (dataURL.isEmpty() && !snapshot && canTakeScreenshotInClient && containsFramesInOtherProcesses(*node)) {
                    if (canSnapshotNodeInClient(*node)) {
                        takesScreenshotInClient = true;
                        clientScreenshotNode = node;
                    }
                } else if (dataURL.isEmpty()) {
                    if (!snapshot) {
                        if (RefPtr nodeFrame = node->document().frame()) {
                            Ref rootFrame = nodeFrame->rootFrame();
                            snapshot = WebCore::snapshotNode(rootFrame, *node, { { }, PixelFormat::BGRA8, ColorSpace::SRGB() });
                        }
                    }

                    if (snapshot)
                        dataURL = encodeDataURL(WTF::move(snapshot), "image/png"_s);
                }
            }
        } else if (RefPtr imageData = JSImageData::toWrapped(vm, possibleTarget)) {
            target = possibleTarget;
            if (InspectorInstrumentation::hasFrontends()) [[unlikely]] {
                if (RefPtr imageBuffer = ImageBuffer::create(imageData->size(), RenderingMode::Unaccelerated, RenderingPurpose::Unspecified, /* scale */ 1, ColorSpace::SRGB(), PixelFormat::BGRA8)) {
                    imageBuffer->putPixelBuffer(imageData->byteArrayPixelBuffer().get(), IntRect(IntPoint(), imageData->size()));
                    dataURL = encodeDataURL(WTF::move(imageBuffer), "image/png"_s);
                }
            }
        } else if (RefPtr imageBitmap = JSImageBitmap::toWrapped(vm, possibleTarget)) {
            target = possibleTarget;
            if (InspectorInstrumentation::hasFrontends()) [[unlikely]] {
                if (RefPtr imageBuffer = imageBitmap->buffer())
                    dataURL = encodeDataURL(WTF::move(imageBuffer), "image/png"_s);
            }
        } else if (RefPtr context = canvasRenderingContext(vm, possibleTarget)) {
            target = possibleTarget;
            if (InspectorInstrumentation::hasFrontends()) [[unlikely]] {
                if (auto result = InspectorCanvas::getContentAsDataURL(*context))
                    dataURL = result.value();
            }
        } else if (RefPtr rect = JSDOMRectReadOnly::toWrapped(vm, possibleTarget)) {
            target = possibleTarget;
            if (InspectorInstrumentation::hasFrontends()) [[unlikely]] {
                auto snapshotRect = enclosingIntRect(rect->toFloatRect());
                if (canTakeScreenshotInClient) {
                    RefPtr page = protect(m_frame)->page();
                    if (page && !snapshotRect.isEmpty() && !ImageBuffer::sizeNeedsClamping(FloatSize { snapshotRect.size() }.scaled(page->deviceScaleFactor()))) {
                        takesScreenshotInClient = true;
                        clientScreenshotRect = snapshotRect;
                    }
                } else {
                    Ref rootFrame = protect(m_frame)->rootFrame();
                    if (RefPtr snapshot = WebCore::snapshotFrameRect(rootFrame, snapshotRect, { { }, PixelFormat::BGRA8, ColorSpace::SRGB() }))
                        dataURL = encodeDataURL(WTF::move(snapshot), "image/png"_s);
                }
            }
        } else {
            String base64;
            if (possibleTarget.getString(lexicalGlobalObject, base64) && base64.length() > 5 && startsWithLettersIgnoringASCIICase(base64, "data:"_s)) {
                target = possibleTarget;
                dataURL = WTF::move(base64);
            }
        }
    }

    if (InspectorInstrumentation::hasFrontends()) [[unlikely]] {
        if (!target) {
            // If no target is provided, capture an image of the viewport. The client takes the main frame's without a rect.
            if (canTakeScreenshotInClient)
                takesScreenshotInClient = true;
            else {
                Ref rootFrame = protect(m_frame)->rootFrame();
                auto viewportRect = protect(rootFrame->view())->unobscuredContentRect();
                if (RefPtr snapshot = WebCore::snapshotFrameRect(rootFrame, viewportRect, { { }, PixelFormat::BGRA8, ColorSpace::SRGB() }))
                    dataURL = encodeDataURL(WTF::move(snapshot), "image/png"_s);
            }
        }

        if (dataURL.isEmpty() && !takesScreenshotInClient) {
            addMessage(makeUnique<Inspector::ConsoleMessage>(MessageSource::ConsoleAPI, MessageType::Image, MessageLevel::Error, "Could not capture screenshot"_s, WTF::move(arguments)));
            return;
        }
    }

    Vector<JSC::Strong<JSC::Unknown>> adjustedArguments(ReserveCapacityTag { }, arguments->argumentCount() + !target);
    adjustedArguments.append({ vm, target ? target : JSC::jsNontrivialString(vm, "Viewport"_s) });
    for (size_t i = (!target ? 0 : 1); i < arguments->argumentCount(); ++i)
        adjustedArguments.append({ vm, arguments->argumentAt(i) });
    auto message = makeUnique<Inspector::ConsoleMessage>(MessageSource::ConsoleAPI, MessageType::Image, MessageLevel::Log, dataURL, ScriptArguments::create(lexicalGlobalObject, WTF::move(adjustedArguments)), lexicalGlobalObject, /* requestIdentifier */ 0, timestamp);
    if (takesScreenshotInClient) {
        // The client adds the image, as the message's text, and sends the message.
        addScreenshotMessageForClientToSend(WTF::move(message), clientScreenshotRect, clientScreenshotNode.get());
        return;
    }
    addMessage(WTF::move(message));
}

} // namespace WebCore
