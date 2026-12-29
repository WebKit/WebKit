// Copyright (C) 2026 Apple Inc. All rights reserved.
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

private import AppKit
private import Observation
private import SwiftUI

@Observable
@MainActor
private final class WebProcessesViewModel {
    private static let noActiveWindowLabel = "No active WebKit2 window"

    var targetWindowTitle: String = WebProcessesViewModel.noActiveWindowLabel
    var canRefresh: Bool = false
    var processGroups: [WebProcessAggregator.ProcessGroupNode] = []

    @ObservationIgnored
    var collapsedProcessIdentifiers: Set<Int32> = []

    func clear() {
        targetWindowTitle = Self.noActiveWindowLabel
        canRefresh = false
        processGroups = []
        collapsedProcessIdentifiers = []
    }
}

private struct WebProcessRow: Identifiable {
    enum Kind {
        case process(WebProcessAggregator.ProcessGroupNode)
        case frame(WebProcessAggregator.FrameNode)
    }

    let id: String
    let kind: Kind

    var primaryText: String {
        switch kind {
        case .process(let group):
            "PID \(group.processIdentifier)\(group.hasMain ? " (Main)" : "")"
        case .frame(let frame):
            frame.site
        }
    }

    var secondaryText: String {
        switch kind {
        case .process(let group):
            if group.frames.isEmpty {
                return "(no frames)"
            }
            let sitesText = group.sites.isEmpty ? "(opaque)" : group.sites.joined(separator: ", ")
            let frameWord = group.frames.count == 1 ? "frame" : "frames"
            return "\(sitesText) (\(group.frames.count) \(frameWord))"
        case .frame(let frame):
            return frame.isMainFrame ? "Main Frame" : "Subframe"
        }
    }

    var urlText: String {
        switch kind {
        case .process:
            ""
        case .frame(let frame):
            frame.urlString ?? ""
        }
    }

    var isProcessGroup: Bool {
        if case .process = kind {
            return true
        }
        return false
    }
}

// FIXME: Use SwiftUI's `Table`/`DisclosureTableRow` directly.
//
// We uses `NSTableCellView` instead of SwiftUI's `Table`/`DisclosureTableRow`
// to avoid the following warning happening on frequent update the view on loading multiple frames such as 3rd-party iframe storm.
//
// ```
// WARNING: Application performed a reentrant operation in its NSTableView delegate.
// This warning will become an assert in the future.
// ```
//
// Even if we use SwiftUI, then it does not make this view's performance slow,
// and the warning might not shown if we don't open this view in heavy frequent loading as like as initial loading of website.
// Even so an unrelated (non-WebKit and debugging application specific) warning would be bother when we're debugging!
// So this hesitate to use SwiftUI's `Table`/`DisclosureTableRow`.
private struct WebProcessesOutlineView: NSViewRepresentable {
    let processGroups: [WebProcessAggregator.ProcessGroupNode]
    let viewModel: WebProcessesViewModel

    private enum ColumnIdentifier {
        static let primary = NSUserInterfaceItemIdentifier("ProcessOrSiteColumn")
        static let secondary = NSUserInterfaceItemIdentifier("SitesOrRoleColumn")
        static let url = NSUserInterfaceItemIdentifier("URLColumn")
    }

    private final class TextTableCellView: NSTableCellView {
        let label: NSTextField

        override init(frame frameRect: NSRect) {
            let label = NSTextField(labelWithString: "")
            label.translatesAutoresizingMaskIntoConstraints = false
            label.lineBreakMode = .byTruncatingMiddle
            label.maximumNumberOfLines = 1
            self.label = label

            super.init(frame: frameRect)
            addSubview(label)

            NSLayoutConstraint.activate([
                label.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 2),
                label.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -2),
                label.centerYAnchor.constraint(equalTo: centerYAnchor),
            ])
        }

        @available(*, unavailable)
        required init?(coder: NSCoder) {
            fatalError("init(coder:) has not been implemented")
        }
    }

    private final class OutlineNode {
        let row: WebProcessRow
        let processIdentifier: Int32?
        let children: [OutlineNode]

        init(group: WebProcessAggregator.ProcessGroupNode) {
            self.row = WebProcessRow(id: "process-\(group.id)", kind: .process(group))
            self.processIdentifier = group.processIdentifier
            self.children = group.frames.map(OutlineNode.init(frame:))
        }

        init(frame: WebProcessAggregator.FrameNode) {
            self.row = WebProcessRow(id: "frame-\(frame.id)", kind: .frame(frame))
            self.processIdentifier = nil
            self.children = []
        }
    }

    @MainActor
    final class Coordinator: NSObject, NSOutlineViewDataSource, NSOutlineViewDelegate {
        private static let processFont = NSFont.monospacedDigitSystemFont(
            ofSize: NSFont.smallSystemFontSize,
            weight: .semibold
        )
        private static let regularFont = NSFont.systemFont(ofSize: NSFont.smallSystemFontSize)

        private let viewModel: WebProcessesViewModel
        private var rootNodes: [OutlineNode] = []
        private var isUpdatingOutline: Bool = false

        init(viewModel: WebProcessesViewModel) {
            self.viewModel = viewModel
        }

        func update(outlineView: NSOutlineView, with groups: [WebProcessAggregator.ProcessGroupNode]) {
            let selectedRowIDs: Set<String> = Set(
                outlineView.selectedRowIndexes.compactMap { rowIndex in
                    (outlineView.item(atRow: rowIndex) as? OutlineNode)?.row.id
                }
            )

            // Prune stale PIDs from collapsed state
            let activePIDs = Set(groups.map(\.processIdentifier))
            viewModel.collapsedProcessIdentifiers.formIntersection(activePIDs)

            rootNodes = groups.map(OutlineNode.init(group:))

            isUpdatingOutline = true
            defer { isUpdatingOutline = false }

            outlineView.reloadData()

            for node in rootNodes where !node.children.isEmpty {
                if let pid = node.processIdentifier, !viewModel.collapsedProcessIdentifiers.contains(pid) {
                    outlineView.expandItem(node)
                }
            }

            if !selectedRowIDs.isEmpty {
                var indexesToSelect = IndexSet()
                for rowIndex in 0..<outlineView.numberOfRows {
                    if let node = outlineView.item(atRow: rowIndex) as? OutlineNode,
                        selectedRowIDs.contains(node.row.id)
                    {
                        indexesToSelect.insert(rowIndex)
                    }
                }
                if !indexesToSelect.isEmpty {
                    outlineView.selectRowIndexes(indexesToSelect, byExtendingSelection: false)
                }
            }
        }

        func outlineView(_ outlineView: NSOutlineView, numberOfChildrenOfItem item: Any?) -> Int {
            if let node = item as? OutlineNode {
                return node.children.count
            }
            return rootNodes.count
        }

        func outlineView(_ outlineView: NSOutlineView, child index: Int, ofItem item: Any?) -> Any {
            if let node = item as? OutlineNode {
                return node.children[index]
            }
            return rootNodes[index]
        }

        func outlineView(_ outlineView: NSOutlineView, isItemExpandable item: Any) -> Bool {
            guard let node = item as? OutlineNode else {
                return false
            }
            return !node.children.isEmpty
        }

        func outlineView(_ outlineView: NSOutlineView, viewFor tableColumn: NSTableColumn?, item: Any) -> NSView? {
            guard let tableColumn,
                let node = item as? OutlineNode
            else {
                return nil
            }

            let identifier = tableColumn.identifier
            let cellView: TextTableCellView
            if let reused = outlineView.makeView(withIdentifier: identifier, owner: self) as? TextTableCellView {
                cellView = reused
            } else {
                let created = TextTableCellView(frame: .zero)
                created.identifier = identifier
                cellView = created
            }

            let text: String
            let font: NSFont
            switch identifier {
            case ColumnIdentifier.primary:
                text = node.row.primaryText
                font = node.row.isProcessGroup ? Self.processFont : Self.regularFont
            case ColumnIdentifier.secondary:
                text = node.row.secondaryText
                font = Self.regularFont
            case ColumnIdentifier.url:
                text = node.row.urlText
                font = Self.regularFont
            default:
                text = ""
                font = Self.regularFont
            }

            let textField = cellView.label
            textField.stringValue = text
            textField.font = font
            textField.toolTip = text.isEmpty ? nil : text
            return cellView
        }

        func outlineViewItemDidExpand(_ notification: Notification) {
            guard !isUpdatingOutline,
                let node = notification.userInfo?["NSObject"] as? OutlineNode,
                let pid = node.processIdentifier
            else {
                return
            }
            viewModel.collapsedProcessIdentifiers.remove(pid)
        }

        func outlineViewItemDidCollapse(_ notification: Notification) {
            guard !isUpdatingOutline,
                let node = notification.userInfo?["NSObject"] as? OutlineNode,
                let pid = node.processIdentifier
            else {
                return
            }
            viewModel.collapsedProcessIdentifiers.insert(pid)
        }
    }

    func makeCoordinator() -> Coordinator {
        Coordinator(viewModel: viewModel)
    }

    private static func makeColumn(
        identifier: NSUserInterfaceItemIdentifier,
        title: String,
        minWidth: CGFloat,
        width: CGFloat
    ) -> NSTableColumn {
        let column = NSTableColumn(identifier: identifier)
        column.title = title
        column.minWidth = minWidth
        column.width = width
        column.resizingMask = [.userResizingMask, .autoresizingMask]
        return column
    }

    func makeNSView(context: Context) -> NSScrollView {
        let outlineView = NSOutlineView()
        outlineView.usesAlternatingRowBackgroundColors = true
        outlineView.rowSizeStyle = .small
        outlineView.columnAutoresizingStyle = .lastColumnOnlyAutoresizingStyle
        outlineView.dataSource = context.coordinator
        outlineView.delegate = context.coordinator

        let primaryColumn = Self.makeColumn(
            identifier: ColumnIdentifier.primary,
            title: "Process / Site",
            minWidth: 120,
            width: 180
        )
        outlineView.addTableColumn(primaryColumn)

        outlineView.addTableColumn(
            Self.makeColumn(
                identifier: ColumnIdentifier.secondary,
                title: "Sites / Role",
                minWidth: 80,
                width: 180
            )
        )
        outlineView.addTableColumn(
            Self.makeColumn(
                identifier: ColumnIdentifier.url,
                title: "URL",
                minWidth: 120,
                width: 280
            )
        )

        let scrollView = NSScrollView()
        scrollView.borderType = .bezelBorder
        scrollView.hasVerticalScroller = true
        scrollView.hasHorizontalScroller = true
        scrollView.autohidesScrollers = true
        scrollView.documentView = outlineView

        context.coordinator.update(outlineView: outlineView, with: processGroups)
        return scrollView
    }

    func updateNSView(_ scrollView: NSScrollView, context: Context) {
        guard let outlineView = scrollView.documentView as? NSOutlineView else {
            return
        }
        context.coordinator.update(outlineView: outlineView, with: processGroups)
    }
}

private struct WebProcessesView: View {
    var viewModel: WebProcessesViewModel
    let onRefresh: () -> Void

    var body: some View {
        VStack(alignment: .leading) {
            HStack(alignment: .center) {
                Text(viewModel.targetWindowTitle)
                    .font(.headline)
                    .lineLimit(1)
                    .truncationMode(.tail)
                    .help(viewModel.targetWindowTitle)
                Spacer()
                Button("Refresh", action: onRefresh)
                    .disabled(!viewModel.canRefresh)
            }

            WebProcessesOutlineView(processGroups: viewModel.processGroups, viewModel: viewModel)
        }
        .padding()
        .frame(minWidth: 480, maxWidth: .infinity, minHeight: 240, maxHeight: .infinity)
    }
}

@MainActor
final class WebProcessListWindowController: NSWindowController, NSWindowDelegate {
    private weak var trackedController: WK2BrowserWindowController?
    private let coordinator = WebProcessAggregator()
    private let viewModel = WebProcessesViewModel()

    init() {
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 680, height: 380),
            styleMask: [.titled, .closable, .miniaturizable, .resizable],
            backing: .buffered,
            defer: true
        )
        window.title = "Web Processes"

        super.init(window: window)
        window.delegate = self

        let hostingView = NSHostingView(
            rootView: WebProcessesView(viewModel: viewModel) { [weak self] in
                self?.onClickRefreshButton()
            }
        )
        hostingView.sizingOptions = [.standardBounds]
        window.contentView = hostingView

        window.center()

        let center = NotificationCenter.default
        center.addObserver(
            self,
            selector: #selector(trackedWindowDidBecomeMain(_:)),
            name: NSWindow.didBecomeMainNotification,
            object: nil
        )
        center.addObserver(
            self,
            selector: #selector(trackedWindowWillClose(_:)),
            name: NSWindow.willCloseNotification,
            object: nil
        )
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    private func getLastFocusedWK2Controller() -> WK2BrowserWindowController? {
        if let mainWindow = NSApp.mainWindow,
            let controller = mainWindow.windowController as? WK2BrowserWindowController
        {
            return controller
        }

        for window in NSApp.orderedWindows where window.isVisible {
            if let controller = window.windowController as? WK2BrowserWindowController {
                return controller
            }
        }

        return nil
    }

    private func updateForWK2BrowserWindow(_ controller: WK2BrowserWindowController) {
        trackedController = controller
        let groups = coordinator.processGroups(for: controller) ?? []
        updateContent(groups)
    }

    private func updateContent(_ groups: [WebProcessAggregator.ProcessGroupNode]) {
        guard let controller = trackedController else {
            viewModel.clear()
            return
        }

        viewModel.targetWindowTitle = controller.window?.title ?? ""
        viewModel.canRefresh = true
        viewModel.processGroups = groups
    }

    override func showWindow(_ sender: Any?) {
        super.showWindow(sender)
        guard let controller = getLastFocusedWK2Controller() else {
            trackedController = nil
            viewModel.clear()
            return
        }
        updateForWK2BrowserWindow(controller)
        coordinator.refresh(controller)
    }

    func windowWillClose(_ notification: Notification) {
        Self.shared = nil
    }

    private func onClickRefreshButton() {
        if let trackedController {
            coordinator.refresh(trackedController)
        } else {
            guard let controller = getLastFocusedWK2Controller() else {
                return
            }
            updateForWK2BrowserWindow(controller)
        }
    }

    @objc
    private func trackedWindowDidBecomeMain(_ notification: Notification) {
        guard window?.isVisible == true else {
            return
        }

        guard let targetWindow = notification.object as? NSWindow,
            let controller = targetWindow.windowController as? WK2BrowserWindowController,
            controller !== trackedController
        else {
            return
        }

        updateForWK2BrowserWindow(controller)
    }

    @objc
    private func trackedWindowWillClose(_ notification: Notification) {
        guard let closingWindow = notification.object as? NSWindow,
            let trackedController,
            closingWindow === trackedController.window
        else {
            return
        }

        self.trackedController = nil
        if window?.isVisible == true {
            updateContent([])
        }

        Task { @MainActor [weak self] in
            guard let self,
                self.window?.isVisible == true,
                self.trackedController == nil,
                let controller = self.getLastFocusedWK2Controller()
            else {
                return
            }

            self.updateForWK2BrowserWindow(controller)
        }
    }

    private static var shared: WebProcessListWindowController?

    static var isSharedWindowVisible: Bool {
        shared?.window?.isVisible == true
    }

    static func showSharedWindow(_ sender: Any?) {
        let controller = shared ?? WebProcessListWindowController()
        shared = controller
        controller.showWindow(sender)
    }

    static func didRefreshFrames(
        _ groups: [WebProcessAggregator.ProcessGroupNode],
        _ controller: WK2BrowserWindowController
    ) {
        guard let shared,
            shared.window?.isVisible == true,
            shared.trackedController === controller
        else {
            return
        }

        shared.updateContent(groups)
    }
}

extension BrowserAppDelegate {
    @MainActor
    @objc
    func showWebProcesses(_ sender: Any?) {
        WebProcessListWindowController.showSharedWindow(sender)
    }
}
