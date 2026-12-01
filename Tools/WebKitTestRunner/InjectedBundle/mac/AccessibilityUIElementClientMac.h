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

#pragma once

#if PLATFORM(MAC)

#include "AccessibilityUIElement.h"
#include <stdint.h>

namespace WTR {

// Client Mac implementation using AXUIElement APIs
class AccessibilityUIElementClientMac final : public AccessibilityUIElement {
public:
    static Ref<AccessibilityUIElementClientMac> create(uint64_t elementToken);
    static Ref<AccessibilityUIElementClientMac> create(const AccessibilityUIElementClientMac&);

    // Create a root element for the UI process (parent process of the current web content process)
    static Ref<AccessibilityUIElementClientMac> createForUIProcess();

    virtual ~AccessibilityUIElementClientMac();

    PlatformUIElement platformUIElement() override;

    // Attribute getters.
    bool isValid() const override;
    bool isEqual(AccessibilityUIElement*) override;
    RefPtr<OpaqueJSString> role() override;
    RefPtr<OpaqueJSString> title() override;
    RefPtr<OpaqueJSString> description() override;
    RefPtr<OpaqueJSString> debugDescription() final;
    RefPtr<OpaqueJSString> rawRoleForTesting() final;
    RefPtr<OpaqueJSString> stringValue() override;
    RefPtr<OpaqueJSString> domIdentifier() const override;
    RefPtr<AccessibilityUIElement> parentElement() final;
    bool isIgnored() const override;
    unsigned childrenCount() override;
    RefPtr<AccessibilityUIElement> childAtIndex(unsigned) override;
    JSValueRef uiElementsForSearchPredicate(JSContextRef, AccessibilityUIElement* startElement, bool isDirectionNext, JSValueRef searchKey, JSStringRef searchText, bool visibleOnly, bool immediateDescendantsOnly, unsigned resultsLimit) override;
    int hierarchicalLevel() const override;
    double minValue() override;
    double maxValue() override;
    double x() override;
    double y() override;
    double width() override;
    double height() override;
    RefPtr<AccessibilityUIElement> elementAtPoint(int x, int y) override;
    bool isFrameGeometryInitialized() const override;

    // Text markers. Markers and ranges hold the same AXTextMarkerRef and AXTextMarkerRangeRef values a client
    // gets, which are copied to and from the UI process by their bytes.
    RefPtr<AccessibilityTextMarker> startTextMarker() override;
    RefPtr<AccessibilityTextMarker> endTextMarker() override;
    RefPtr<AccessibilityTextMarker> textMarkerForPoint(int x, int y) override;
    RefPtr<AccessibilityTextMarker> startTextMarkerForBounds(int x, int y, int width, int height) override;
    RefPtr<AccessibilityTextMarker> endTextMarkerForBounds(int x, int y, int width, int height) override;
    RefPtr<AccessibilityTextMarkerRange> textMarkerRangeForMarkers(AccessibilityTextMarker*, AccessibilityTextMarker*) override;
    RefPtr<OpaqueJSString> stringForTextMarkerRange(AccessibilityTextMarkerRange*) override;

    // Actions.
    void showMenu() override;
    void press() override;

    // Helpers.
    RefPtr<OpaqueJSString> getStringAttribute(const char* attributeName) const;
    double getNumberAttribute(const char* attributeName) const;
    Vector<RefPtr<AccessibilityUIElement>> getChildren() const;
    Vector<RefPtr<AccessibilityUIElement>> getChildrenInRange(unsigned location, unsigned length) const;

private:
    AccessibilityUIElementClientMac(uint64_t elementToken);
    AccessibilityUIElementClientMac(const AccessibilityUIElementClientMac&);

    uint64_t m_elementToken { 0 };
};

} // namespace WTR

#endif // PLATFORM(MAC)
