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

#include "config.h"
#include "AccessibilityUIElementClientMac.h"

#if PLATFORM(MAC)

#import "AccessibilityTextMarker.h"
#import "AccessibilityTextMarkerRange.h"
#import "DataFunctions.h"
#import "DictionaryFunctions.h"
#import "InjectedBundle.h"
#import <JavaScriptCore/JSStringRef.h>
#import <JavaScriptCore/JSValueRef.h>
#import <JavaScriptCore/OpaqueJSString.h>
#import <WebKit/WKBundle.h>
#import <WebKit/WKBundlePrivate.h>
#import <pal/spi/mac/HIServicesSPI.h>
#import <wtf/RetainPtr.h>

namespace WTR {

// IPC helper functions for client accessibility
static WKRetainPtr<WKTypeRef> axSendRequest(const char* name, WKTypeRef body)
{
    return InjectedBundle::singleton().accessibilityController()->sendClientAccessibilityRequest(name, body);
}

static uint64_t axGetRoot()
{
    WKRetainPtr returnData = axSendRequest("AXGetRoot", nullptr);

    if (!returnData || WKGetTypeID(returnData.get()) != WKUInt64GetTypeID())
        return 0;

    uint64_t token = WKUInt64GetValue(static_cast<WKUInt64Ref>(returnData.get()));
    return token;
}

static WKRetainPtr<WKStringRef> axCopyAttributeValueAsString(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);

    WKRetainPtr returnData = axSendRequest("AXCopyAttributeValueAsString", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKStringGetTypeID())
        return nullptr;

    return static_cast<WKStringRef>(returnData.get());
}

static std::optional<uint64_t> axCopyAttributeValueAsElementToken(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);

    WKRetainPtr returnData = axSendRequest("AXCopyAttributeValueAsElement", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKUInt64GetTypeID())
        return std::nullopt;

    uint64_t token = WKUInt64GetValue(static_cast<WKUInt64Ref>(returnData.get()));
    return token;
}

static WKRetainPtr<WKArrayRef> axCopyAttributeValueAsElementArray(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);

    WKRetainPtr returnData = axSendRequest("AXCopyAttributeValueAsElementArray", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKArrayGetTypeID())
        return nullptr;

    return static_cast<WKArrayRef>(returnData.get());
}

static std::optional<double> axCopyAttributeValueAsNumber(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);

    WKRetainPtr returnData = axSendRequest("AXCopyAttributeValueAsNumber", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKDoubleGetTypeID())
        return std::nullopt;

    double value = WKDoubleGetValue(static_cast<WKDoubleRef>(returnData.get()));
    return value;
}

static std::optional<bool> axCopyAttributeValueAsBoolean(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);

    WKRetainPtr returnData = axSendRequest("AXCopyAttributeValueAsBoolean", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKBooleanGetTypeID())
        return std::nullopt;

    bool value = WKBooleanGetValue(static_cast<WKBooleanRef>(returnData.get()));
    return value;
}

static bool axElementsAreEqual(uint64_t elementToken, uint64_t otherElementToken)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "otherElementToken", otherElementToken);

    WKRetainPtr returnData = axSendRequest("AXElementsAreEqual", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKBooleanGetTypeID())
        return false;

    bool value = WKBooleanGetValue(static_cast<WKBooleanRef>(returnData.get()));
    return value;
}

static std::pair<double, double> axCopyAttributeValueAsPoint(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);

    WKRetainPtr returnData = axSendRequest("AXCopyAttributeValueAsPoint", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKDictionaryGetTypeID())
        return { 0, 0 };

    auto resultDict = static_cast<WKDictionaryRef>(returnData.get());
    double x = doubleValue(resultDict, "x");
    double y = doubleValue(resultDict, "y");
    return { x, y };
}

static std::pair<double, double> axCopyAttributeValueAsSize(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);

    WKRetainPtr returnData = axSendRequest("AXCopyAttributeValueAsSize", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKDictionaryGetTypeID())
        return { 0, 0 };

    auto resultDict = static_cast<WKDictionaryRef>(returnData.get());
    double width = doubleValue(resultDict, "width");
    double height = doubleValue(resultDict, "height");
    return { width, height };
}

static std::optional<uint64_t> axElementAtPosition(uint64_t elementToken, double x, double y)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "x", x);
    setValue(dictionary, "y", y);

    WKRetainPtr returnData = axSendRequest("AXElementAtPosition", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKUInt64GetTypeID())
        return std::nullopt;

    uint64_t token = WKUInt64GetValue(static_cast<WKUInt64Ref>(returnData.get()));
    return token;
}

static void axPerformAction(uint64_t elementToken, const char* actionName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "actionName", actionName);

    axSendRequest("AXPerformAction", dictionary.get());
}

// Generic attribute requests. Values use the encoding of TestController::axAttributeValueToWK: elements are
// tokens, and text markers and ranges are their bytes.
static WKRetainPtr<WKTypeRef> axCopyAttributeValue(uint64_t elementToken, const char* attributeName)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);
    return axSendRequest("AXCopyAttributeValue", dictionary.get());
}

static WKRetainPtr<WKTypeRef> axCopyParameterizedAttributeValue(uint64_t elementToken, const char* attributeName, WKTypeRef parameter)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "elementToken", elementToken);
    setValue(dictionary, "attributeName", attributeName);
    WKDictionarySetItem(dictionary.get(), toWK("parameter").get(), parameter);
    return axSendRequest("AXCopyParameterizedAttributeValue", dictionary.get());
}

static WKRetainPtr<WKDictionaryRef> pointToWK(double x, double y)
{
    WKRetainPtr point = adoptWK(WKMutableDictionaryCreate());
    setValue(point, "x", x);
    setValue(point, "y", y);
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "AXPoint", point);
    return dictionary;
}

static WKRetainPtr<WKDictionaryRef> rectToWK(double x, double y, double width, double height)
{
    WKRetainPtr rect = adoptWK(WKMutableDictionaryCreate());
    setValue(rect, "x", x);
    setValue(rect, "y", y);
    setValue(rect, "width", width);
    setValue(rect, "height", height);
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "AXRect", rect);
    return dictionary;
}

static WKRetainPtr<WKDataRef> textMarkerBytes(AXTextMarkerRef marker)
{
    auto bytes = AXTextMarkerGetByteSpan(marker);
    return adoptWK(WKDataCreate(bytes.data(), bytes.size()));
}

static RetainPtr<AXTextMarkerRef> textMarkerFromBytes(WKTypeRef value)
{
    WKDataRef data = dataValue(value);
    if (!data)
        return nullptr;
    auto bytes = WKDataGetSpan(data);
    return adoptCF(AXTextMarkerCreate(kCFAllocatorDefault, bytes.data(), bytes.size()));
}

static AXTextMarkerRef platformTextMarker(AccessibilityTextMarker* marker)
{
    return marker ? (__bridge AXTextMarkerRef)marker->platformTextMarker() : nullptr;
}

static WKRetainPtr<WKDictionaryRef> textMarkerToWK(AXTextMarkerRef marker)
{
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "AXTextMarker", textMarkerBytes(marker));
    return dictionary;
}

static WKRetainPtr<WKDictionaryRef> textMarkerRangeToWK(AccessibilityTextMarkerRange* range)
{
    auto rangeRef = range ? (__bridge AXTextMarkerRangeRef)range->platformTextMarkerRange() : nullptr;
    if (!rangeRef)
        return nullptr;
    RetainPtr start = adoptCF(AXTextMarkerRangeCopyStartMarker(rangeRef));
    RetainPtr end = adoptCF(AXTextMarkerRangeCopyEndMarker(rangeRef));
    if (!start || !end)
        return nullptr;
    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    setValue(dictionary, "AXTextMarkerRangeStart", textMarkerBytes(start.get()));
    setValue(dictionary, "AXTextMarkerRangeEnd", textMarkerBytes(end.get()));
    return dictionary;
}

// Like the in-process implementation, a missing marker is a marker object wrapping nil rather than null.
static Ref<AccessibilityTextMarker> textMarkerFromWK(WKTypeRef value)
{
    RetainPtr<AXTextMarkerRef> marker;
    if (WKDictionaryRef dictionary = dictionaryValue(value))
        marker = textMarkerFromBytes(WTR::value(dictionary, "AXTextMarker"));
    return AccessibilityTextMarker::create((__bridge id)marker.get());
}

static RefPtr<AccessibilityTextMarkerRange> textMarkerRangeFromWK(WKTypeRef value)
{
    WKDictionaryRef dictionary = dictionaryValue(value);
    if (!dictionary)
        return nullptr;
    RetainPtr start = textMarkerFromBytes(WTR::value(dictionary, "AXTextMarkerRangeStart"));
    RetainPtr end = textMarkerFromBytes(WTR::value(dictionary, "AXTextMarkerRangeEnd"));
    if (!start || !end)
        return nullptr;
    RetainPtr range = adoptCF(AXTextMarkerRangeCreate(kCFAllocatorDefault, start.get(), end.get()));
    return AccessibilityTextMarkerRange::create((__bridge id)range.get());
}

Ref<AccessibilityUIElementClientMac> AccessibilityUIElementClientMac::create(uint64_t elementToken)
{
    return adoptRef(*new AccessibilityUIElementClientMac(elementToken));
}

Ref<AccessibilityUIElementClientMac> AccessibilityUIElementClientMac::create(const AccessibilityUIElementClientMac& other)
{
    return adoptRef(*new AccessibilityUIElementClientMac(other));
}

Ref<AccessibilityUIElementClientMac> AccessibilityUIElementClientMac::createForUIProcess()
{
    return create(axGetRoot());
}

AccessibilityUIElementClientMac::AccessibilityUIElementClientMac(uint64_t elementToken)
    : AccessibilityUIElement(nullptr)
    , m_elementToken(elementToken)
{
}

AccessibilityUIElementClientMac::AccessibilityUIElementClientMac(const AccessibilityUIElementClientMac& other)
    : AccessibilityUIElement(other)
    , m_elementToken(other.m_elementToken)
{
}

AccessibilityUIElementClientMac::~AccessibilityUIElementClientMac()
{
}

PlatformUIElement AccessibilityUIElementClientMac::platformUIElement()
{
    // Client elements don't have a local platform element
    return nullptr;
}

bool AccessibilityUIElementClientMac::isValid() const
{
    return m_elementToken;
}

// Like the in-process implementation, string attributes are never null: a missing value is an empty
// string. Values can briefly be missing in client mode, e.g. while a cross-site iframe is being attached.
RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::getStringAttribute(const char* attributeName) const
{
    WKRetainPtr value = isValid() ? axCopyAttributeValueAsString(m_elementToken, attributeName) : nullptr;
    return OpaqueJSString::tryCreate((value ? toWTFString(value.get()) : emptyString()).impl());
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::role()
{
    WKRetainPtr value = isValid() ? axCopyAttributeValueAsString(m_elementToken, "AXRole") : nullptr;
    return OpaqueJSString::tryCreate((makeString("AXRole: "_s, value ? toWTFString(value.get()) : emptyString())).releaseImpl());
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::title()
{
    return getStringAttribute("AXTitle");
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::description()
{
    return getStringAttribute("AXDescription");
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::debugDescription()
{
    return getStringAttribute("_AXDebugDescription");
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::rawRoleForTesting()
{
    return getStringAttribute("_AXRawRoleForTesting");
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::stringValue()
{
    return getStringAttribute("AXValue");
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::domIdentifier() const
{
    return getStringAttribute("AXDOMIdentifier");
}

double AccessibilityUIElementClientMac::getNumberAttribute(const char* attributeName) const
{
    if (!isValid())
        return 0;

    return axCopyAttributeValueAsNumber(m_elementToken, attributeName).value_or(0);
}

int AccessibilityUIElementClientMac::hierarchicalLevel() const
{
    return static_cast<int>(getNumberAttribute("AXDisclosureLevel"));
}

double AccessibilityUIElementClientMac::minValue()
{
    return getNumberAttribute("AXMinValue");
}

double AccessibilityUIElementClientMac::maxValue()
{
    return getNumberAttribute("AXMaxValue");
}

double AccessibilityUIElementClientMac::x()
{
    if (!isValid())
        return 0;
    auto [x, y] = axCopyAttributeValueAsPoint(m_elementToken, "AXPosition");
    return x;
}

double AccessibilityUIElementClientMac::y()
{
    if (!isValid())
        return 0;
    auto [x, y] = axCopyAttributeValueAsPoint(m_elementToken, "AXPosition");
    return y;
}

double AccessibilityUIElementClientMac::width()
{
    if (!isValid())
        return 0;
    auto [width, height] = axCopyAttributeValueAsSize(m_elementToken, "AXSize");
    return width;
}

double AccessibilityUIElementClientMac::height()
{
    if (!isValid())
        return 0;
    auto [width, height] = axCopyAttributeValueAsSize(m_elementToken, "AXSize");
    return height;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementClientMac::elementAtPoint(int x, int y)
{
    if (!isValid())
        return nullptr;
    std::optional token = axElementAtPosition(m_elementToken, x, y);
    return token ? create(*token).ptr() : nullptr;
}

Vector<RefPtr<AccessibilityUIElement>> AccessibilityUIElementClientMac::getChildren() const
{
    Vector<RefPtr<AccessibilityUIElement>> children;
    if (!isValid())
        return children;

    WKRetainPtr value = axCopyAttributeValueAsElementArray(m_elementToken, "AXChildren");
    if (!value)
        return children;

    size_t count = WKArrayGetSize(value.get());
    for (size_t i = 0; i < count; i++) {
        WKTypeRef item = WKArrayGetItemAtIndex(value.get(), i);
        if (WKGetTypeID(item) == WKUInt64GetTypeID()) {
            uint64_t childToken = WKUInt64GetValue(static_cast<WKUInt64Ref>(item));
            children.append(AccessibilityUIElementClientMac::create(childToken));
        }
    }

    return children;
}

Vector<RefPtr<AccessibilityUIElement>> AccessibilityUIElementClientMac::getChildrenInRange(unsigned location, unsigned length) const
{
    Vector allChildren = getChildren();

    if (location >= allChildren.size())
        return { };

    unsigned end = std::min(location + length, static_cast<unsigned>(allChildren.size()));
    Vector<RefPtr<AccessibilityUIElement>> result(ReserveCapacityTag { }, end - location);

    for (unsigned i = location; i < end; i++)
        result.append(allChildren[i]);

    return result;
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementClientMac::parentElement()
{
    std::optional token = axCopyAttributeValueAsElementToken(m_elementToken, "AXParent");
    return token ? create(*token).ptr() : nullptr;
}

bool AccessibilityUIElementClientMac::isEqual(AccessibilityUIElement* otherElement)
{
    if (!otherElement)
        return false;
    return axElementsAreEqual(m_elementToken, static_cast<AccessibilityUIElementClientMac*>(otherElement)->m_elementToken);
}

bool AccessibilityUIElementClientMac::isFrameGeometryInitialized() const
{
    return axCopyAttributeValueAsBoolean(m_elementToken, "_AXFrameGeometryInitialized").value_or(false);
}

bool AccessibilityUIElementClientMac::isIgnored() const
{
    return axCopyAttributeValueAsBoolean(m_elementToken, "_AXIsIgnoredForTesting").value_or(false);
}

unsigned AccessibilityUIElementClientMac::childrenCount()
{
    return getChildren().size();
}

RefPtr<AccessibilityUIElement> AccessibilityUIElementClientMac::childAtIndex(unsigned index)
{
    Vector children = getChildrenInRange(index, 1);
    return children.size() == 1 ? children[0] : nullptr;
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementClientMac::startTextMarker()
{
    if (!isValid())
        return nullptr;
    return textMarkerFromWK(axCopyAttributeValue(m_elementToken, "AXStartTextMarker").get());
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementClientMac::endTextMarker()
{
    if (!isValid())
        return nullptr;
    return textMarkerFromWK(axCopyAttributeValue(m_elementToken, "AXEndTextMarker").get());
}

// Points and bounds are screen coordinates with a top-left origin, like x() and y().
RefPtr<AccessibilityTextMarker> AccessibilityUIElementClientMac::textMarkerForPoint(int x, int y)
{
    if (!isValid())
        return nullptr;
    return textMarkerFromWK(axCopyParameterizedAttributeValue(m_elementToken, "AXTextMarkerForPosition", pointToWK(x, y).get()).get());
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementClientMac::startTextMarkerForBounds(int x, int y, int width, int height)
{
    if (!isValid())
        return nullptr;
    return textMarkerFromWK(axCopyParameterizedAttributeValue(m_elementToken, "AXStartTextMarkerForBounds", rectToWK(x, y, width, height).get()).get());
}

RefPtr<AccessibilityTextMarker> AccessibilityUIElementClientMac::endTextMarkerForBounds(int x, int y, int width, int height)
{
    if (!isValid())
        return nullptr;
    return textMarkerFromWK(axCopyParameterizedAttributeValue(m_elementToken, "AXEndTextMarkerForBounds", rectToWK(x, y, width, height).get()).get());
}

RefPtr<AccessibilityTextMarkerRange> AccessibilityUIElementClientMac::textMarkerRangeForMarkers(AccessibilityTextMarker* startMarker, AccessibilityTextMarker* endMarker)
{
    auto start = platformTextMarker(startMarker);
    auto end = platformTextMarker(endMarker);
    if (!isValid() || !start || !end)
        return nullptr;

    WKRetainPtr markers = adoptWK(WKMutableArrayCreate());
    WKArrayAppendItem(markers.get(), textMarkerToWK(start).get());
    WKArrayAppendItem(markers.get(), textMarkerToWK(end).get());
    return textMarkerRangeFromWK(axCopyParameterizedAttributeValue(m_elementToken, "AXTextMarkerRangeForTextMarkers", markers.get()).get());
}

RefPtr<OpaqueJSString> AccessibilityUIElementClientMac::stringForTextMarkerRange(AccessibilityTextMarkerRange* range)
{
    WKRetainPtr rangeValue = textMarkerRangeToWK(range);
    if (!isValid() || !rangeValue)
        return nullptr;

    WKRetainPtr value = axCopyParameterizedAttributeValue(m_elementToken, "AXStringForTextMarkerRange", rangeValue.get());
    if (!value || WKGetTypeID(value.get()) != WKStringGetTypeID())
        return OpaqueJSString::tryCreate(emptyString().impl());
    return OpaqueJSString::tryCreate(toWTFString(static_cast<WKStringRef>(value.get())).releaseImpl());
}

void AccessibilityUIElementClientMac::showMenu()
{
    if (!isValid())
        return;

    axPerformAction(m_elementToken, "AXShowMenu");
}

void AccessibilityUIElementClientMac::press()
{
    if (!isValid())
        return;

    axPerformAction(m_elementToken, "AXPress");
}

JSValueRef AccessibilityUIElementClientMac::uiElementsForSearchPredicate(JSContextRef context, AccessibilityUIElement* startElement, bool isDirectionNext, JSValueRef searchKey, JSStringRef searchText, bool visibleOnly, bool immediateDescendantsOnly, unsigned resultsLimit)
{
    if (!isValid())
        return nullptr;

    WKRetainPtr dictionary = adoptWK(WKMutableDictionaryCreate());
    WTR::setValue(dictionary, "elementToken", m_elementToken);

    uint64_t startElementToken = 0;
    if (startElement) {
        // In client mode, all elements are AccessibilityUIElementClientMac.
        startElementToken = static_cast<AccessibilityUIElementClientMac*>(startElement)->m_elementToken;
    }
    WTR::setValue(dictionary, "startElementToken", startElementToken);

    WTR::setValue(dictionary, "isDirectionNext", isDirectionNext);
    WTR::setValue(dictionary, "resultsLimit", static_cast<uint64_t>(resultsLimit));
    WTR::setValue(dictionary, "visibleOnly", visibleOnly);
    WTR::setValue(dictionary, "immediateDescendantsOnly", immediateDescendantsOnly);

    if (searchKey && JSValueIsString(context, searchKey)) {
        RefPtr jsStr = adoptRef(JSValueToStringCopy(context, searchKey, nullptr));
        WTR::setValue(dictionary, "searchKey", jsStr.get());
    }

    if (searchText && JSStringGetLength(searchText))
        WTR::setValue(dictionary, "searchText", searchText);

    WKRetainPtr returnData = axSendRequest("AXSearchPredicate", dictionary.get());

    if (!returnData || WKGetTypeID(returnData.get()) != WKArrayGetTypeID())
        return nullptr;

    WKArrayRef resultArray = static_cast<WKArrayRef>(returnData.get());
    size_t count = WKArrayGetSize(resultArray);

    Vector<RefPtr<AccessibilityUIElement>> elements(ReserveCapacityTag { }, count);
    for (size_t i = 0; i < count; i++) {
        WKTypeRef item = WKArrayGetItemAtIndex(resultArray, i);
        if (WKGetTypeID(item) == WKUInt64GetTypeID()) {
            uint64_t childToken = WKUInt64GetValue(static_cast<WKUInt64Ref>(item));
            elements.append(AccessibilityUIElementClientMac::create(childToken));
        }
    }

    return makeJSArray(context, elements);
}

} // namespace WTR

#endif // PLATFORM(MAC)
