/*
 * Copyright (C) 2011, 2015 Google Inc. All rights reserved.
 * Copyright (C) 2016-2024 Apple Inc. All rights reserved.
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

#pragma once

#include <span>
#include <wtf/Forward.h>
#include <wtf/OptionSet.h>
#include <wtf/Platform.h>

typedef const struct OpaqueJSContext* JSContextRef;
typedef struct OpaqueJSString* JSStringRef;
typedef struct OpaqueJSValue* JSObjectRef;

#if PLATFORM(COCOA)
#define TEST_SUPPORT_EXPORT WTF_EXPORT_PRIVATE
#else
#define TEST_SUPPORT_EXPORT
#endif

namespace WebCore {
class LocalFrame;
enum class ParserContentPolicy : uint8_t;
}

namespace WebCoreTestSupport {

TEST_SUPPORT_EXPORT void initializeNames();

TEST_SUPPORT_EXPORT void injectInternalsObject(JSContextRef);
TEST_SUPPORT_EXPORT void resetInternalsObject(JSContextRef);
TEST_SUPPORT_EXPORT void monitorWheelEvents(WebCore::LocalFrame&, bool clearLatchingState);
TEST_SUPPORT_EXPORT void setWheelEventMonitorTestCallbackAndStartMonitoring(bool expectWheelEndOrCancel, bool expectMomentumEnd, WebCore::LocalFrame&, JSContextRef, JSObjectRef);
TEST_SUPPORT_EXPORT void clearWheelEventTestMonitor(WebCore::LocalFrame&);

NODELETE TEST_SUPPORT_EXPORT void setLogChannelToAccumulate(const String& name);
NODELETE TEST_SUPPORT_EXPORT void clearAllLogChannelsToAccumulate();
TEST_SUPPORT_EXPORT void initializeLogChannelsIfNecessary();
NODELETE TEST_SUPPORT_EXPORT void setAllowsAnySSLCertificate(bool);
NODELETE TEST_SUPPORT_EXPORT bool allowsAnySSLCertificate();
TEST_SUPPORT_EXPORT void setLinkedOnOrAfterEverythingForTesting();

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
NODELETE TEST_SUPPORT_EXPORT void setAccessibilityIsolatedTreeEnabled(bool);
NODELETE TEST_SUPPORT_EXPORT bool isAccessibilityIsolatedTreeModeEnabled();
TEST_SUPPORT_EXPORT void setAccessibilityTestTeardownCallback(Function<void()>&&);
TEST_SUPPORT_EXPORT void notifyAccessibilityTestTeardown();
#endif

NODELETE TEST_SUPPORT_EXPORT void installMockGamepadProvider();
TEST_SUPPORT_EXPORT void connectMockGamepad(unsigned index);
TEST_SUPPORT_EXPORT void disconnectMockGamepad(unsigned index);
TEST_SUPPORT_EXPORT void setMockGamepadDetails(unsigned index, const String& gamepadID, const String& mapping, unsigned axisCount, unsigned buttonCount, bool supportsDualRumble, bool wasConnected);
TEST_SUPPORT_EXPORT void setMockGamepadAxisValue(unsigned index, unsigned axisIndex, double value);
TEST_SUPPORT_EXPORT void setMockGamepadButtonValue(unsigned index, unsigned buttonIndex, double value);

TEST_SUPPORT_EXPORT void setupNewlyCreatedServiceWorker(uint64_t serviceWorkerIdentifier);
// Makes the dedicated and shared workers created after the call have the internals object.
TEST_SUPPORT_EXPORT void setupWorkerInternals();
    
TEST_SUPPORT_EXPORT void setAdditionalSupportedImageTypesForTesting(const String&);

#if ENABLE(JIT_OPERATION_VALIDATION) || ENABLE(JIT_OPERATION_DISASSEMBLY)
#if ENABLE(JIT_OPERATION_DISASSEMBLY)
TEST_SUPPORT_EXPORT void populateDisassemblyLabels();
#else
inline void populateDisassemblyLabels() { }
#endif

#if ENABLE(JIT_OPERATION_VALIDATION)
TEST_SUPPORT_EXPORT void populateJITOperations();
#else
inline void populateJITOperations() { populateDisassemblyLabels(); }
#endif

#else
inline void populateJITOperations() { }
#endif // ENABLE(JIT_OPERATION_VALIDATION) || ENABLE(JIT_OPERATION_DISASSEMBLY)

TEST_SUPPORT_EXPORT bool testDocumentFragmentParseXML(const String&, OptionSet<WebCore::ParserContentPolicy>);

// GC DOM objects of the main thread's VM that are pinned (a C++ Ref, RefPtr or CheckedPtr from
// outside the GC heap), one "<type> <pin count>" entry per object. Same as Internals::gcDOMPinnedObjects().
TEST_SUPPORT_EXPORT Vector<String> gcDOMPinnedObjects();

// Leak debugging (--world-leaks): when the environment variable WEBKIT_GC_DOM_LEAK_PATHS names a file, appends to it
// the shortest retaining paths (GCDebugging heap snapshot, with root reasons and pins) of every live document without
// a frame. Does nothing otherwise.
TEST_SUPPORT_EXPORT void dumpGCDOMRetainingPathsOfFramelessDocumentsIfRequested(const String& label);

#if HAVE(TEXT_SCALE_FACTOR)
TEST_SUPPORT_EXPORT double textScaleFactorForContentSizeCategory(const String&);
#endif

#if ENABLE(WEB_AUDIO)
TEST_SUPPORT_EXPORT void testSincResamplerProcessBuffer(std::span<const float> source, std::span<float> destination, double scaleFactor);
#endif

} // namespace WebCoreTestSupport
