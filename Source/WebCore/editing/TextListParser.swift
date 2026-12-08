// Copyright (C) 2025-2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

// Operators like `==` make Swift look up C++ operators in every namespace that WebCore_Private
// makes visible, including JSC types whose definitions are in JSC submodules that WebCore_Private
// doesn't import. Importing them makes those definitions reachable.
import JavaScriptCore_Private.Cxx
import WebCore_Private
import wtf

// MARK: Parsing

/// Parses the Smart Lists marker at the start of a line of text.
///
/// Only the text before the first space is considered, and it must be exactly one of:
///
/// - `*` or `•`, for an unordered list with `disc` markers.
/// - `-`, `‐`, `–`, or `—`, for an unordered list whose marker is that dash followed by two no-break spaces.
/// - A number from 1 to 999 without leading zeros, followed by `.` or `)`, for an ordered list with `decimal`
///   markers that starts at that number.
///
/// - Parameters:
///   - text: The text from the start of the line.
///   - list: Set to the list that the marker describes, if there is one.
/// - Returns: Whether `text` starts with a marker.
@_expose(Cxx)
func parseTextList(_ text: WTF.String, into list: inout WebCore.TextList) -> Bool {
    guard let parsedList = textList(forMarkerAtStartOf: text) else {
        return false
    }
    list = parsedList
    return true
}

/// Returns whether two lists' markers are compatible, so that the lists can be merged into one.
///
/// Ordered lists are compatible regardless of their starting item numbers. Unordered lists are compatible only
/// if they have the same marker.
@_expose(Cxx)
func areCompatibleListMarkers(_ a: WebCore.TextList, _ b: WebCore.TextList) -> Bool {
    guard a.ordered == b.ordered else {
        return false
    }
    return a.ordered || WebCore.CxxInteropSupport.listStyleTypesAreEqual(a.styleType, b.styleType)
}

private func textList(forMarkerAtStartOf text: WTF.String) -> WebCore.TextList? {
    // `WTF.String`'s subscript reads UTF-16 code units, so a combining mark can't merge with the marker or with
    // the space after it.
    var markerLength: UInt32 = 0
    while markerLength < text.length(), text[markerLength] != WTF.Unicode.space {
        markerLength += 1
    }

    if markerLength == 1 {
        switch text[0] {
        case ascii("*"), WTF.Unicode.bullet:
            return WebCore.TextList(styleType: WebCore.Style.ListStyleType(WebCore.CSS.Keyword.Disc()))
        case WTF.Unicode.hyphenMinus, WTF.Unicode.hyphen, WTF.Unicode.emDash, WTF.Unicode.enDash:
            let styleType = WebCore.Style.ListStyleType(consuming: WebCore.Style.String(value: dashListMarkerString(text[0])))
            return WebCore.TextList(styleType: styleType)
        default:
            return nil
        }
    }

    guard let start = startingItemNumber(ofOrderedListMarkerIn: text, length: markerLength) else {
        return nil
    }
    let styleType = WebCore.Style.ListStyleType(WebCore.CSS.Keyword.Decimal())
    return WebCore.TextList(styleType: styleType, startingItemNumber: start, ordered: true)
}

/// Returns the number in an ordered list marker like `12.` or `12)`, made of the first `length` code units of
/// `text`, or `nil` if they aren't 1 to 3 ASCII digits without a leading zero, followed by `.` or `)`.
private func startingItemNumber(ofOrderedListMarkerIn text: WTF.String, length: UInt32) -> Int32? {
    guard (2...4).contains(length), text[length - 1] == ascii(".") || text[length - 1] == ascii(")") else {
        return nil
    }

    var number: Int32 = 0
    for index in 0..<(length - 1) {
        let digit = text[index]
        guard (ascii("0")...ascii("9")).contains(digit), index > 0 || digit != ascii("0") else {
            return nil
        }
        number = number * 10 + Int32(digit - ascii("0"))
    }
    return number
}

/// Returns the marker string of a dashed list: the dash followed by two no-break spaces.
private func dashListMarkerString(_ dash: CChar16) -> WTF.String {
    var builder = WTF.StringBuilder()
    builder.append(dash)
    builder.append(WTF.Unicode.noBreakSpace)
    builder.append(WTF.Unicode.noBreakSpace)

    // `StringBuilder.toString()` returns a reference, which Swift imports as an unsafe pointer. Take the
    // string from an `AtomString` instead; `Style.ListStyleType` atomizes it anyway.
    var atom = builder.toAtomString()
    return atom.releaseString()
}

/// Returns an ASCII character as a UTF-16 code unit.
private func ascii(_ character: Unicode.Scalar) -> CChar16 {
    CChar16(character.value)
}

// MARK: Activation

/// Returns whether inserting `text` at `selection` can turn the line into a Smart List.
///
/// Smart Lists must be enabled, and only typing a space at a caret that isn't already in a list activates them.
@_expose(Cxx)
func selectionAllowsSmartLists(_ text: WTF.String, _ selection: WebCore.VisibleSelection) -> Bool {
    guard WebCore.CxxInteropSupport.isSmartListsEnabled(selection) else {
        return false
    }

    guard text.length() == 1, text[0] == WTF.Unicode.space, selection.isCaret() else {
        return false
    }

    let list = WebCore.enclosingList(WebCore.CxxInteropSupport.selectionBase(selection).anchorNode())
    // Swift 6.3 can't call `RefPtr<HTMLElement>::get()`.
    // FIXME: Remove the #if once WebKit no longer builds Swift with Swift 6.3.
    #if compiler(>=6.4)
    return list.get() == nil
    #else
    return !list.__convertToBool()
    #endif
}

// MARK: List attributes

/// Returns the attributes for a list element that Smart Lists just created or appended to.
///
/// - Parameters:
///   - element: The list element.
///   - list: The list whose items were added to the element.
/// - Returns: The element's `start`, `style`, and `class` attributes. A null value means no attribute.
@_expose(Cxx)
func nodeAttributesForSmartList(
    _ element: WebCore.StyledElement,
    _ list: WebCore.TextList
) -> WebCore.CxxInteropSupport.SmartListAttributes {
    var attributes = WebCore.CxxInteropSupport.SmartListAttributes()
    attributes.start = startingOrdinal(of: list, in: element) ?? WTF.AtomString()
    attributes.style = inlineStyle(of: element, with: list.styleType) ?? WTF.AtomString()
    attributes.className = className(of: list)
    return attributes
}

private func startingOrdinal(of list: WebCore.TextList, in element: WebCore.StyledElement) -> WTF.AtomString? {
    guard list.ordered else {
        return nil
    }

    assert(list.styleType.isDecimal())
    assert(list.startingItemNumber > 0)

    // This is either a newly created list, or an existing list that was just appended to. In the case of the
    // latter, the existing list's ordering takes precedence over any new elements. The Swift `HTMLNames` may only be
    // used on the main thread, where editing runs.
    guard unsafe !element.hasAttributeWithoutSynchronization(WebCore.HTMLNames.startAttr) else {
        return nil
    }

    return WTF.AtomString.number(list.startingItemNumber)
}

private func inlineStyle(of element: WebCore.StyledElement, with listStyleType: WebCore.Style.ListStyleType) -> WTF.AtomString? {
    guard element.renderer() != nil else {
        assertionFailure("A list element that Smart Lists just changed should have a renderer")
        return nil
    }

    let style = (element.inlineStyle()?.mutableCopy() ?? WebCore.MutableStyleProperties.create()).ptr()
    style.setProperty(.ListStyleType, consuming: WebCore.CxxInteropSupport.createCSSValue(element, listStyleType))

    let text = style.asTextAtom(WebCore.CSS.SerializationContext())
    return text.isNull() ? nil : text
}

private func className(of list: WebCore.TextList) -> WTF.AtomString {
    if list.ordered {
        assert(list.styleType.isDecimal())
        return .appleDecimalListClass
    }

    if list.styleType.isDisc() {
        return .appleDiscListClass
    }

    assert(list.styleType.isString())
    return .appleDashListClass
}

extension WTF.AtomString {
    // `ASCIILiteral` holds a pointer, so Swift treats it as unsafe. These point to string literals.

    fileprivate static var appleDashListClass: WTF.AtomString {
        unsafe WTF.AtomString(WebCore.AppleDashListClass)
    }

    fileprivate static var appleDecimalListClass: WTF.AtomString {
        unsafe WTF.AtomString(WebCore.AppleDecimalListClass)
    }

    fileprivate static var appleDiscListClass: WTF.AtomString {
        unsafe WTF.AtomString(WebCore.AppleDiscListClass)
    }
}

// MARK: Helpers

extension WebCore.TextList {
    fileprivate init(styleType: WebCore.Style.ListStyleType, startingItemNumber: Int32 = 0, ordered: Bool = false) {
        self.init()
        self.styleType = styleType
        self.startingItemNumber = startingItemNumber
        self.ordered = ordered
    }
}
