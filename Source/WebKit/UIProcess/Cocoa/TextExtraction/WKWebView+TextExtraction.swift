// Copyright (C) 2024 Apple Inc. All rights reserved.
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

#if HAVE_UIINTELLIGENCESUPPORT_FRAMEWORK

import WebKit_Internal
import WebKit_Private

@_spiOnly public import UIIntelligenceSupport

#if WTF_PLATFORM_IOS_FAMILY
#if hasAttribute(diagnose)
@diagnose(UnusedImportAccess, as: ignored, reason: "Needed for exposed SPI")
#endif
@_spi(UIIntelligenceSupport) public import UIKit
#else
#if hasAttribute(diagnose)
@diagnose(UnusedImportAccess, as: ignored, reason: "Needed for exposed SPI")
#endif
@_spi(UIIntelligenceSupport) public import AppKit
#endif

#if hasAttribute(diagnose)
@diagnose(DeprecatedDeclaration, as: ignored, reason: "Intentionally uses 5-argument init for macOS 26 compatibility")
#endif
private func createEditable(for editable: WKTextExtractionEditable?) -> IntelligenceElement.Text.Editable? {
    guard let editable else {
        return nil
    }

    let makeEditable = IntelligenceElement.Text.Editable.init as (String?, String?, String?, Bool, Bool) -> IntelligenceElement.Text.Editable
    return makeEditable(editable.label, editable.placeholder, nil, editable.isSecure, editable.isFocused)
}

#if canImport(UIIntelligenceSupport, _version: 9052)
private func createButton(movingTitleAndImageOutOf subelements: inout [IntelligenceElement]) -> IntelligenceElement.Button {
    func removeFirstSubelement(where matches: (IntelligenceElement.Content) -> Bool) -> IntelligenceElement? {
        guard let index = subelements.firstIndex(where: { matches($0.content) }) else {
            return nil
        }
        return subelements.remove(at: index)
    }

    let title = removeFirstSubelement {
        if case .text = $0 { true } else { false }
    }
    let image = removeFirstSubelement {
        if case .image = $0 { true } else { false }
    }
    return IntelligenceElement.Button(title: title, image: image, role: .normal, enablement: .unknown)
}
#endif

#if canImport(UIIntelligenceSupport, _version: 8429)
private func createScrollable(for item: WKTextExtractionScrollableItem) -> IntelligenceElement.Scrollable {
    var scrollableAxes: IntelligenceElement.Axis = []
    if item.canScrollHorizontally {
        scrollableAxes.insert(.horizontal)
    }
    if item.canScrollVertically {
        scrollableAxes.insert(.vertical)
    }
    return IntelligenceElement.Scrollable(
        boundsSize: item.visibleSize,
        contentSize: item.contentSize,
        contentOffset: item.contentOffset,
        contentInsets: .zero,
        scrollableAxes: scrollableAxes
    )
}
#endif

#if canImport(UIIntelligenceSupport.Radar193651939)
private func createToggleTitle(for checkbox: WKTextExtractionTextFormControlItem) -> IntelligenceElement? {
    guard !checkbox.label.isEmpty else {
        return nil
    }
    let text = IntelligenceElement.Text(attributedText: AttributedString(checkbox.label), editable: nil)
    return IntelligenceElement(boundingBox: checkbox.rectInWebView, content: .text(text))
}

private func createToggle(for checkbox: WKTextExtractionTextFormControlItem) -> IntelligenceElement.Toggle {
    let state: IntelligenceElement.Toggle.State =
        if checkbox.isIndeterminate { .mixed } else if checkbox.isChecked { .on } else { .off }
    return IntelligenceElement.Toggle(
        title: createToggleTitle(for: checkbox),
        image: nil,
        state: state,
        style: checkbox.isSwitch ? .switch : .checkbox,
        enablement: checkbox.isDisabled ? .disabled : .enabled
    )
}
#endif

private func createElementContent(for item: WKTextExtractionItem, subelements: inout [IntelligenceElement]) -> IntelligenceElement.Content {
    switch item {
    #if canImport(UIIntelligenceSupport, _version: 9052)
    case let container as WKTextExtractionContainerItem where container.container == .button:
        return .button(createButton(movingTitleAndImageOutOf: &subelements))
    #endif
    #if canImport(UIIntelligenceSupport, _version: 8429)
    case let scrollable as WKTextExtractionScrollableItem where scrollable.canScrollHorizontally || scrollable.canScrollVertically:
        return .scrollable(createScrollable(for: scrollable))
    #endif
    #if canImport(UIIntelligenceSupport.Radar193651939)
    case let checkbox as WKTextExtractionTextFormControlItem where checkbox.controlType == "checkbox":
        return .toggle(createToggle(for: checkbox))
    #endif
    case let text as WKTextExtractionTextItem:
        var content = AttributedString(text.content)
        if text.selectedRange.location != NSNotFound {
            if let range = Range(text.selectedRange, in: content) {
                content[range].intelligenceSelected = true
            }
        }
        for link in text.links {
            if let range = Range(link.range, in: content) {
                content[range].intelligenceLink = link.url as URL
            }
        }
        return .text(IntelligenceElement.Text(attributedText: content, editable: createEditable(for: text.editable)))
    case let image as WKTextExtractionImageItem:
        return .image(IntelligenceElement.Image(name: image.name, textDescription: image.altText))
    default:
        return .base
    }
}

private struct ContextMenuSource {
    let nodeIdentifier: String
    let remoteContextWrapper: UIIntelligenceCollectionRemoteContextWrapper

    func applyExportableData(to element: inout IntelligenceElement) {
        #if canImport(UIIntelligenceSupport, _version: "9127.1.2")
        if #available(macOS 27.0, iOS 27.0, visionOS 27.0, *) {
            element.exportableData = remoteContextWrapper.remoteContext.contextMenuInvocation?.exportableData
        }
        #endif
    }
}

private func createIntelligenceElement(item: WKTextExtractionItem, contextMenuSource: ContextMenuSource?) -> IntelligenceElement {
    var subelements = item.children.map { child in
        createIntelligenceElement(item: child, contextMenuSource: contextMenuSource)
    }
    let content = createElementContent(for: item, subelements: &subelements)
    var element = IntelligenceElement(boundingBox: item.rectInWebView, content: content)
    if let contextMenuSource, item.nodeIdentifier == contextMenuSource.nodeIdentifier {
        #if canImport(UIIntelligenceSupport.Radar165004762)
        element.isContextMenuSource = true
        #endif
        contextMenuSource.applyExportableData(to: &element)
    }
    element.subelements = subelements
    return element
}

@_spi(WKIntelligenceSupport)
extension WKWebView {
    // swift-format-ignore: NoLeadingUnderscores
    open override var _intelligenceBaseClass: AnyClass {
        WKWebView.self
    }

    // swift-format-ignore: NoLeadingUnderscores
    open override func _intelligenceCollectContent(in visibleRect: CGRect, collector: UIIntelligenceElementCollector) {
        #if canImport(UIIntelligenceSupport, _version: 9007)
        let context = collector.context.createRemoteContext(description: "WKWebView")
        #else
        let context = collector.context.createRemoteContext()
        #endif
        collector.collect(.remote(context))
    }

    #if canImport(UIIntelligenceSupport.Radar194851838)
    static func origin(of url: URL) -> IntelligenceElement.WebContent.Origin? {
        let defaultPorts = ["http": 80, "https": 443, "ws": 80, "wss": 443]
        guard let scheme = url.scheme?.lowercased(), let defaultPort = defaultPorts[scheme],
            let host = url.host(percentEncoded: true)?.lowercased(), !host.isEmpty
        else {
            return nil
        }
        let nonDefaultPort = url.port.flatMap { $0 == defaultPort ? nil : UInt16(exactly: $0) }
        let bracketedHost = host.contains(":") && !host.hasPrefix("[") ? "[\(host)]" : host
        return IntelligenceElement.WebContent.Origin(scheme: scheme, host: bracketedHost, port: nonDefaultPort)
    }
    #endif

    // swift-format-ignore: NoLeadingUnderscores
    open override func _intelligenceCollectRemoteContent(
        in visibleRect: CGRect,
        remoteContextWrapper: UIIntelligenceCollectionRemoteContextWrapper
    ) {
        Task { @MainActor in
            let coordinator = IntelligenceCollectionCoordinator.shared
            let collector = coordinator.createCollector(remoteContextWrapper: remoteContextWrapper)

            let contextMenuSource = _activeContextMenuTargetNodeIdentifier.map {
                ContextMenuSource(nodeIdentifier: $0, remoteContextWrapper: remoteContextWrapper)
            }
            var elements: [IntelligenceElement] = []
            if let rootElement = await extractIntelligenceElement(in: visibleRect, contextMenuSource: contextMenuSource) {
                elements.append(rootElement)
            }

            #if canImport(UIIntelligenceSupport.Radar194851838)
            let committedURL: URL? = _committedURL
            var webContent = IntelligenceElement.WebContent(origin: committedURL.flatMap(Self.origin(of:)))
            #if canImport(UIIntelligenceSupport.Radar194851729)
            if remoteContextWrapper.remoteContext.request.includeCustomTextRepresentations {
                #if ENABLE_TEXT_EXTRACTION_ENHANCEMENTS
                let nodeIdentifierFormatter = textExtractionNodeIdentifierFormatter(collector: collector)
                #else
                let nodeIdentifierFormatter: (@MainActor (Swift.String) -> Swift.String)? = nil
                #endif
                let customTextRepresentation = await customTextRepresentation(
                    in: visibleRect,
                    nodeIdentifierFormatter: nodeIdentifierFormatter
                )
                let committedURLAfterExtraction: URL? = _committedURL
                if committedURLAfterExtraction.flatMap(Self.origin(of:)) == webContent.origin {
                    webContent.customTextRepresentation = customTextRepresentation
                }
            }
            #endif
            var webContentElement = IntelligenceElement(
                boundingBox: CGRect(origin: .zero, size: bounds.size),
                content: .webContent(webContent),
                subelements: elements
            )
            #if ENABLE_TEXT_EXTRACTION_ENHANCEMENTS
            enhanceIntelligenceElement(&webContentElement, collector: collector)
            #endif
            collector.collect(webContentElement)
            #else
            for element in elements {
                collector.collect(element)
            }
            #endif

            coordinator.finishCollection(collector)
        }
    }
}

extension WKWebView {
    fileprivate func extractIntelligenceElement(
        in visibleRect: CGRect,
        contextMenuSource: ContextMenuSource?
    ) async -> IntelligenceElement? {
        let configuration = _WKTextExtractionConfiguration()
        configuration.targetRect = visibleRect
        configuration.mergeParagraphs = true
        configuration.skipNearlyTransparentContent = true
        configuration.nodeIdentifierInclusion = .none
        configuration.eventListenerCategories = []
        configuration.includeAccessibilityAttributes = false
        configuration.filterOptions = []
        guard let rootItem = await _requestTextExtraction(configuration) else {
            return nil
        }
        return createIntelligenceElement(item: rootItem, contextMenuSource: contextMenuSource)
    }

    // swift-format-ignore: AllPublicDeclarationsHaveDocumentation
    @_spi(Testing)
    public func intelligenceElementForTesting() async -> IntelligenceElement? {
        await extractIntelligenceElement(in: bounds, contextMenuSource: nil)
    }
}

#if canImport(UIIntelligenceSupport.Radar194851729)

extension WKWebView {
    func customTextRepresentation(
        in visibleRect: CGRect,
        nodeIdentifierFormatter: (@MainActor (Swift.String) -> Swift.String)? = nil
    ) async -> IntelligenceElement.CustomTextRepresentation? {
        let configuration = _WKTextExtractionConfiguration()
        configuration.nodeIdentifierFormatter = nodeIdentifierFormatter
        configuration.targetRect = visibleRect
        configuration.includeRects = false
        configuration.includeSelectOptions = false
        configuration.maxWordsPerParagraph = 10
        configuration.filterOptions = []
        configuration.includeClippedContent = false
        configuration.shortenURLs = true
        configuration.eventListenerCategories = .click
        let revision = _textExtractionRevision
        guard let result = await _extractDebugText(with: configuration) else {
            return nil
        }

        return IntelligenceElement.CustomTextRepresentation(
            text: result.textContent,
            revision: revision
        )
    }
}

#endif // canImport(UIIntelligenceSupport.Radar194851729)

@_spi(Testing)
extension WKWebView {
    /// Whether this build of WebKit was compiled against a UIIntelligenceSupport that has custom text representations.
    nonisolated public static var supportsCustomTextRepresentationsForTesting: Bool {
        #if canImport(UIIntelligenceSupport.Radar194851729)
        true
        #else
        false
        #endif
    }

    /// The custom text representation of the whole view, with its revision, or `nil` if it is unsupported.
    public func customTextRepresentationForTesting() async -> (text: Swift.String, revision: UInt64)? {
        #if canImport(UIIntelligenceSupport.Radar194851729)
        guard let representation = await customTextRepresentation(in: bounds) else {
            return nil
        }
        return (representation.text, representation.revision)
        #else
        nil
        #endif
    }
}

#endif // HAVE_UIINTELLIGENCESUPPORT_FRAMEWORK
