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

#if ENABLE_BACK_FORWARD_LIST_SWIFT

import WebCore_Private
import WebKit_Internal
import wtf

// A note on swift-format-ignore: NeverForceUnwrap:
// This file currently aims to closely adhere to the C++ original which uses
// RefPtr.get() and friends frequently; this is functionally similar to force
// unwrapping so that's been retained.

extension WebKit.WebBackForwardListItem {
    #if hasAttribute(diagnose)
    @diagnose(DeprecatedDeclaration, as: ignored, reason: "Uses __urlUnsafe() until Swift 6.5 is required")
    #endif
    private borrowing func getUrlCopy() -> WTF.String {
        // Safety: we immediately make a copy of the string before
        // it could be freed or mutated. FIXME(rdar://145054011): remove
        // this.
        unsafe __urlUnsafe().pointee
    }

    var url: WTF.String {
        getUrlCopy()
    }
}

// Some of these utility functions would be better in WebBackForwardListSwiftUtilities.h
// but can't be put there as we are unable to use swift::Array and swift::String
// rdar://161270632

// FIXME(rdar://130765784): We should be able use the built-in ===, but AnyObject currently excludes foreign reference types
func === (_ lhs: WebKit.WebBackForwardListItem, _ rhs: WebKit.WebBackForwardListItem) -> Bool {
    // Safety: Swift represents all reference types, including foreign reference types, as raw pointers
    unsafe unsafeBitCast(lhs, to: UnsafeRawPointer.self) == unsafeBitCast(rhs, to: UnsafeRawPointer.self)
}

@_expose(Cxx)
final class WebBackForwardList {
    private static let defaultCapacity = 100

    var page: WebKit.WeakPtrWebPageProxy
    // Optional just because of an initialization order issue.
    // Always occupied after initialization finished.
    var messageForwarder: RefWebBackForwardListMessageForwarder?

    var entries: [WebKit.WebBackForwardListItem] = []
    var currentIndex: Int?

    // Set while dispatching an IPC message coming from a provisional (process-swapped) process, where the
    // message may legitimately reference an unexpected file: URL. See setHandlingProvisionalMessage(_:).
    private var handlingProvisionalMessage = false

    private enum Direction {
        case backward
        case forward
    }

    private static let shouldSkipItemsWithoutUserGestureForWebKitAPI: Bool = {
        #if WTF_PLATFORM_COCOA
        return WTF.linkedOnOrAfterSDKWithBehavior(WTF.SDKAlignedBehavior.AllBackForwardItemsWithoutUserGestureInvisibleToUI)
        #else
        return false
        #endif
    }()

    // @used ensures these are retained even under -O -wmo: rdar://179098545
    @used
    init(page: WebKit.WeakPtrWebPageProxy) {
        self.page = page
        self.messageForwarder = WebKit.WebBackForwardListMessageForwarder.create(target: self)
        WebKit.LogChannel.BackForward().debugLog
            .log("(Back/Forward) Created WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public)")
    }

    deinit {
        WebKit.LogChannel.BackForward().debugLog
            .log("(Back/Forward) Destroying WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public)")
        // A WebBackForwardList should never be destroyed unless it's associated page has been closed or is invalid.
        assert(page.get().map { !$0.hasRunningProcess() } ?? (currentIndex == nil))
    }

    @used
    func getMessageReceiver() -> RefWebBackForwardListMessageForwarder {
        // Guaranteed to be Some after construction
        // swift-format-ignore: NeverForceUnwrap
        self.messageForwarder!
    }

    @used
    func itemForID(identifier: WebCore.BackForwardItemIdentifier) -> WebKit.RefPtrWebBackForwardListItem {
        WebKit.RefPtrWebBackForwardListItem(entryForID(identifier))
    }

    private func entryForID(_ identifier: WebCore.BackForwardItemIdentifier) -> WebKit.WebBackForwardListItem? {
        // FIXME: consider restructuring this a bit. It's a bit odd that it basically refers
        // to a map within WebBackForwardListItem. Maybe WebBackForwardList should
        // own that map. This is a pre-existing quirk of the C++ implementation, not a
        // new Swift thing.
        guard let page = page.get() else {
            return nil
        }

        guard let item = WebKit.WebBackForwardListItem.itemForID(identifier) else {
            return nil
        }
        // The disable switch falls back to resolving against the process-global map without regard for
        // which page owns the item.
        if WebKit.SecurityFlags.radar183491061() && !contentsMatch(item.pageID(), page.identifier()) {
            return nil
        }
        return item
    }

    @used
    func pageClosed() {
        WebKit.LogChannel.BackForward().debugLog
            .log(
                "(Back/Forward) WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public) had its page closed with current size \(self.entries.count)"
            )

        // We should have always started out with an m_page and we should never close the page twice
        #if compiler(>=6.4)
        let pageAvailable = Bool(fromCxx: page)
        #else
        let pageAvailable = page.__convertToBool()
        #endif
        assert(pageAvailable)
        if pageAvailable {
            for item in entries {
                didRemoveItem(item: item)
            }
        }

        page.clear()
        entries.removeAll()
        currentIndex = nil
    }

    private func assertValidIndex() {
        assert(currentIndex.map { $0 < entries.count } ?? true)
    }

    func addItem(newItem: WebKit.WebBackForwardListItem) {
        assertValidIndex()

        guard let page = page.get() else {
            return
        }

        var removedItems: [WebKit.WebBackForwardListItem] = []

        var itemBeingLeft: WebKit.WebBackForwardListItem?
        if let initialCurrentIndex = currentIndex {
            itemBeingLeft = entries[initialCurrentIndex]

            // Toss everything in the forward list.
            let targetSize = initialCurrentIndex + 1
            removedItems.reserveCapacity(entries.count - targetSize)

            while entries.count > targetSize {
                // swift-format-ignore: NeverForceUnwrap
                didRemoveItem(item: entries.last!)
                removedItems.append(entries.removeLast())
            }

            // Toss the first item if the list is getting too big, as long as we're not using it
            // (or even if we are, if we only want 1 entry).
            // swift-format-ignore: NeverForceUnwrap
            if entries.count >= WebBackForwardList.defaultCapacity && currentIndex! > 0 {
                // swift-format-ignore: NeverForceUnwrap
                didRemoveItem(item: entries.first!)
                removedItems.append(entries.removeFirst())

                if entries.isEmpty {
                    currentIndex = nil
                } else {
                    // swift-format-ignore: NeverForceUnwrap
                    currentIndex = currentIndex! - 1
                }
            }
        } else {
            // If we have no current item index we should also not have any entries.
            // (This in future could be proven by using a Swift enum.)
            assert(entries.isEmpty)

            // But just in case it does happen in practice we'll get back in to a consistent state now before adding the new item.
            for item in entries {
                didRemoveItem(item: item)
            }
            removedItems.append(contentsOf: entries)
            entries.removeAll()
        }

        var shouldKeepCurrentItem = true

        if let initialCurrentIndex = currentIndex {
            shouldKeepCurrentItem = page.shouldKeepCurrentBackForwardListItemInList(entries[initialCurrentIndex])
            if shouldKeepCurrentItem {
                currentIndex = initialCurrentIndex + 1
            }
        } else {
            assert(entries.isEmpty)
            currentIndex = 0
        }

        // swift-format-ignore: NeverForceUnwrap
        let unwrappedCurrentIndex = currentIndex!
        if !shouldKeepCurrentItem {
            // m_current should never be pointing past the end of the entries Vector.
            // If it is, something has gone wrong and we should not try to swap in the new item.
            assert(unwrappedCurrentIndex < entries.count)
            removedItems.append(entries[unwrappedCurrentIndex])
            entries[unwrappedCurrentIndex] = newItem
        } else {
            // m_current should never be pointing more than 1 past the end of the entries Vector.
            // If it is, something has gone wrong and we should not try to insert the new item.
            assert(unwrappedCurrentIndex <= entries.count)
            if unwrappedCurrentIndex <= entries.count {
                entries.insert(newItem, at: unwrappedCurrentIndex)
            }
        }

        // Snapshot the item we are leaving only if back/forward navigation can return to it, now that the new item follows it.
        if let itemBeingLeft, shouldKeepCurrentItem,
            canGoToItemAtIndexSkippingItemsWithoutUserGesture(index: unwrappedCurrentIndex - 1)
        {
            page.recordAutomaticNavigationSnapshotOfItem(itemBeingLeft)
        }

        WebKit.LogChannel.BackForward().debugLog
            .log(
                "(Back/Forward) WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public) added an item. Current size \(self.entries.count), current index \(unwrappedCurrentIndex), threw away \(removedItems.count) items"
            )
        page.didChangeBackForwardList(
            newItem,
            consuming: WebKit.BackForwardListItemVector(removedItems.lazy.map { WebKit.RefWebBackForwardListItem($0) })
        )
    }

    @used
    func goToItem(item: WebKit.WebBackForwardListItem) {
        assertValidIndex()

        guard !entries.isEmpty else {
            return
        }
        guard let page = page.get() else {
            return
        }
        guard let priorCurrentIndex = currentIndex else {
            return
        }

        let targetIndex = entries.firstIndex(where: { $0 === item })

        // If the target item wasn't even in the list, there's nothing else to do.
        guard var targetIndex else {
            WebKit.LogChannel.BackForward().debugLog
                .log(
                    "(Back/Forward) WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public) could not go to item \(String(item.identifier().toString()) ?? "", privacy: .public) \(String(item.url) ?? "") because it was not found"
                )
            return
        }

        if targetIndex < priorCurrentIndex {
            let delta = entries.count - targetIndex - 1
            let deltaValue = if delta > 10 { "over10" } else { delta.description }
            page.logDiagnosticMessage(
                WebCore.DiagnosticLoggingKeys.backNavigationDeltaKey(),
                WTF.String(deltaValue),
                WebCore.ShouldSample.No
            )
        }

        // If we're going to an item different from the current item, ask the client if the current
        // item should remain in the list.
        let currentItem = entries[priorCurrentIndex]
        var shouldKeepCurrentItem = true
        if !(currentItem === item) {
            page.recordAutomaticNavigationSnapshot()
            shouldKeepCurrentItem = page.shouldKeepCurrentBackForwardListItemInList(currentItem)
        }

        // If the client said to remove the current item, remove it and then update the target index.
        var removedItems: [WebKit.WebBackForwardListItem] = []
        if !shouldKeepCurrentItem {
            removedItems.append(entries.remove(at: priorCurrentIndex))
            // swift-format-ignore: NeverForceUnwrap
            targetIndex = entries.firstIndex(where: { $0 === item })!
        }

        currentIndex = targetIndex

        WebKit.LogChannel.BackForward().debugLog
            .log(
                "(Back/Forward) WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public) going to item \(String(item.identifier().toString()) ?? "", privacy: .public), is now at index \(targetIndex)"
            )
        page.didChangeBackForwardList(
            Optional.none,
            consuming: WebKit.BackForwardListItemVector(removedItems.lazy.map { WebKit.RefWebBackForwardListItem($0) })
        )
    }

    @used
    func currentItem() -> WebKit.RefPtrWebBackForwardListItem {
        WebKit.RefPtrWebBackForwardListItem(currentEntry())
    }

    private func currentEntry() -> WebKit.WebBackForwardListItem? {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return nil
        }
        #else
        guard page.__convertToBool() else {
            return nil
        }
        #endif

        guard let currentIndex else {
            return nil
        }

        return entries[currentIndex]
    }

    @used
    func backItem() -> WebKit.RefPtrWebBackForwardListItem {
        WebKit.RefPtrWebBackForwardListItem(backEntry())
    }

    private func backEntry() -> WebKit.WebBackForwardListItem? {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return nil
        }
        #else
        guard page.__convertToBool() else {
            return nil
        }
        #endif

        guard let currentIndex else {
            return nil
        }

        guard !WebBackForwardList.shouldSkipItemsWithoutUserGestureForWebKitAPI else {
            return itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(direction: .backward, startingIndex: currentIndex).item
        }

        guard currentIndex > 0 else {
            return nil
        }
        return entries[currentIndex - 1]
    }

    @used
    func forwardItem() -> WebKit.RefPtrWebBackForwardListItem {
        WebKit.RefPtrWebBackForwardListItem(forwardEntry())
    }

    private func forwardEntry() -> WebKit.WebBackForwardListItem? {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return nil
        }
        #else
        guard page.__convertToBool() else {
            return nil
        }
        #endif

        guard let currentIndex else {
            return nil
        }

        guard !WebBackForwardList.shouldSkipItemsWithoutUserGestureForWebKitAPI else {
            return itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(direction: .forward, startingIndex: currentIndex).item
        }

        guard currentIndex < entries.count - 1 else {
            return nil
        }

        return entries[currentIndex + 1]
    }

    @used
    func itemAtDeltaFromCurrentIndex(delta: Int, allowSkipping: Bool = true) -> WebKit.RefPtrWebBackForwardListItem {
        WebKit.RefPtrWebBackForwardListItem(entryAtDeltaFromCurrentIndex(delta: delta, allowSkipping: allowSkipping))
    }

    private func entryAtDeltaFromCurrentIndex(delta: Int, allowSkipping: Bool) -> WebKit.WebBackForwardListItem? {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return nil
        }
        #else
        guard page.__convertToBool() else {
            return nil
        }
        #endif

        guard let currentIndex else {
            return nil
        }

        let (targetIndex, overflow) = currentIndex.addingReportingOverflow(delta)
        if overflow || targetIndex < 0 {
            return nil
        }

        // API requests to get the current item will always get the current item without any skipping logic.
        guard delta != 0 else {
            return itemAtIndexWithoutSkipping(index: currentIndex).item
        }

        guard allowSkipping && WebBackForwardList.shouldSkipItemsWithoutUserGestureForWebKitAPI else {
            return itemAtIndexWithoutSkipping(index: currentIndex + delta).item
        }

        let direction: Direction = delta < 0 ? .backward : .forward
        var stepsLeft = abs(delta)
        var nextIndex = currentIndex
        while stepsLeft > 0 {
            let result = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(direction: direction, startingIndex: nextIndex)
            stepsLeft -= 1
            if result.item == nil || stepsLeft == 0 {
                return result.item
            }
            nextIndex = result.index
        }

        return nil
    }

    func itemAtIndexWithoutSkipping(index: Int) -> (item: WebKit.WebBackForwardListItem?, index: Int) {
        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return (nil, index)
        }
        #else
        guard page.__convertToBool() else {
            return (nil, index)
        }
        #endif

        if index < 0 || index >= entries.count {
            return (nil, index)
        }

        return (entries[index], index)
    }

    private func rawBackListEntryCount() -> Int {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return 0
        }
        #else
        guard page.__convertToBool() else {
            return 0
        }
        #endif

        guard let currentIndex else {
            return 0
        }

        return currentIndex
    }

    private func rawForwardListEntryCount() -> Int {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return 0
        }
        #else
        guard page.__convertToBool() else {
            return 0
        }
        #endif

        guard let currentIndex = currentIndex else {
            return 0
        }

        return entries.count - (currentIndex + 1)
    }

    @used
    func backListCountForAPI() -> Int {
        backListWithLimitInternal(limit: UInt(rawBackListEntryCount()), makeAPIArray: false).count
    }

    @used
    func forwardListCountForAPI() -> Int {
        forwardListWithLimitInternal(limit: UInt(rawForwardListEntryCount()), makeAPIArray: false).count
    }

    private func rawCounts() -> WebKit.WebBackForwardListCounts {
        WebKit.WebBackForwardListCounts(backCount: UInt32(rawBackListEntryCount()), forwardCount: UInt32(rawForwardListEntryCount()))
    }

    private static func makeListPairResult(
        items: [WebKit.WebBackForwardListItem],
        makeAPIArray: Bool
    ) -> (count: Int, array: API.RefAPIArray?) {
        let count = items.count
        guard makeAPIArray else {
            return (count: count, array: nil)
        }
        let array = count > 0 ? API.Array.create(list: items.map { WebKit.toAPIObject($0) }) : API.Array.create()
        return (count: count, array: array)
    }

    @used
    func backListAsAPIArrayWithLimit(limit: UInt) -> API.RefAPIArray {
        // swift-format-ignore: NeverForceUnwrap
        backListWithLimitInternal(limit: limit, makeAPIArray: true).array!
    }

    @used
    func forwardListAsAPIArrayWithLimit(limit: UInt) -> API.RefAPIArray {
        // swift-format-ignore: NeverForceUnwrap
        forwardListWithLimitInternal(limit: limit, makeAPIArray: true).array!
    }

    private func backListWithLimitInternal(limit: UInt, makeAPIArray: Bool) -> (count: Int, array: API.RefAPIArray?) {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }
        #else
        guard page.__convertToBool() else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }
        #endif

        guard let unwrappedCurrentIndex = currentIndex else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }

        let backListSize = rawBackListEntryCount()
        var size = min(backListSize, Int(limit))
        guard size > 0 else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }
        assert(backListSize >= size)

        guard !WebBackForwardList.shouldSkipItemsWithoutUserGestureForWebKitAPI else {
            var items: [WebKit.WebBackForwardListItem] = []
            var nextStartingIndex = unwrappedCurrentIndex
            while size > 0 {
                let result = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(
                    direction: .backward,
                    startingIndex: nextStartingIndex
                )
                if let item = result.item {
                    items.append(item)
                }
                size -= 1
                if result.item == nil || size == 0 || result.index == 0 {
                    break
                }
                nextStartingIndex = result.index
            }
            items.reverse()
            return WebBackForwardList.makeListPairResult(items: items, makeAPIArray: makeAPIArray)
        }

        let startIndex = backListSize - size
        let backItems = Array(entries[startIndex..<startIndex + size])
        return WebBackForwardList.makeListPairResult(items: backItems, makeAPIArray: makeAPIArray)
    }

    private func forwardListWithLimitInternal(limit: UInt, makeAPIArray: Bool) -> (count: Int, array: API.RefAPIArray?) {
        assertValidIndex()

        #if compiler(>=6.4)
        guard Bool(fromCxx: page) else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }
        #else
        guard page.__convertToBool() else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }
        #endif

        guard let unwrappedCurrentIndex = currentIndex else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }

        var size = min(rawForwardListEntryCount(), Int(limit))
        guard size > 0 else {
            return WebBackForwardList.makeListPairResult(items: [], makeAPIArray: makeAPIArray)
        }

        guard !WebBackForwardList.shouldSkipItemsWithoutUserGestureForWebKitAPI else {
            var items: [WebKit.WebBackForwardListItem] = []
            var nextStartingIndex = unwrappedCurrentIndex
            while size > 0 {
                let result = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(
                    direction: .forward,
                    startingIndex: nextStartingIndex
                )
                if let item = result.item {
                    items.append(item)
                }
                size -= 1
                if result.item == nil || size == 0 || result.index == 0 {
                    break
                }
                nextStartingIndex = result.index
            }
            return WebBackForwardList.makeListPairResult(items: items, makeAPIArray: makeAPIArray)
        }

        let startIndex = unwrappedCurrentIndex + 1
        let forwardItems = Array(entries[startIndex..<startIndex + size])
        return WebBackForwardList.makeListPairResult(items: forwardItems, makeAPIArray: makeAPIArray)
    }

    func removeAllItems() {
        assertValidIndex()

        WebKit.LogChannel.BackForward().debugLog
            .log(
                "(Back/Forward) WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public) removeAllItems (has \(self.entries.count) of them)"
            )

        guard let page = page.get() else {
            return
        }

        for item in entries {
            didRemoveItem(item: item)
        }
        currentIndex = nil

        let entriesCopy = entries
        entries.removeAll()
        page.didChangeBackForwardList(
            Optional.none,
            consuming: WebKit.BackForwardListItemVector(entriesCopy.lazy.map { WebKit.RefWebBackForwardListItem($0) })
        )
    }

    @used
    func clear() {
        assertValidIndex()

        WebKit.LogChannel.BackForward().debugLog
            .log(
                "(Back/Forward) WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public) clear (has \(self.entries.count) of them)"
            )

        let size = entries.count
        guard let page = page.get() else {
            return
        }
        guard size > 1 else {
            return
        }

        guard let unwrappedCurrentItem = currentEntry() else {
            // We should only ever have no current item if we also have no current item index.
            assert(currentIndex == nil)

            // But just in case it does happen in practice we should get back into a consistent state now.
            removeAllItems()
            return
        }

        for item in entries where !(item === unwrappedCurrentItem) {
            didRemoveItem(item: item)
        }

        var removedItems: [WebKit.WebBackForwardListItem] = []
        removedItems.reserveCapacity(size - 1)

        if let unwrappedCurrentIndex = currentIndex {
            for (i, entry) in entries.enumerated() where i != unwrappedCurrentIndex {
                removedItems.append(entry)
            }
        }

        currentIndex = 0
        entries.removeAll()
        entries.append(unwrappedCurrentItem)
        page.didChangeBackForwardList(
            nil,
            consuming: WebKit.BackForwardListItemVector(removedItems.lazy.map { WebKit.RefWebBackForwardListItem($0) })
        )
    }

    @used
    func backForwardListState(filter: WebBackForwardListItemFilter) -> WebKit.BackForwardListState {
        assertValidIndex()

        var backForwardListState = WebKit.BackForwardListState()
        if let currentIndex {
            setOptionalUInt32Value(&backForwardListState.currentIndex, UInt32(currentIndex))
        }

        for (i, entry) in entries.enumerated() {
            #if compiler(>=6.5)
            let hasFilter = Bool(fromCxx: filter.pointee)
            #else
            let hasFilter = filter.pointee.__convertToBool()
            #endif
            if hasFilter && !filter.pointee(entry) {
                if let stateCurrentIndex = Optional(fromCxx: backForwardListState.currentIndex) {
                    if i <= stateCurrentIndex && stateCurrentIndex != 0 {
                        setOptionalUInt32Value(&backForwardListState.currentIndex, stateCurrentIndex - 1)
                    }
                }
                continue
            }
            appendToBackForwardStateItems(&backForwardListState.items, entry)
        }

        if backForwardListState.items.isEmpty() {
            backForwardListState.currentIndex = nil
        } else if let currentIndex = Optional(fromCxx: backForwardListState.currentIndex) {
            if backForwardListState.items.size() <= currentIndex {
                setOptionalUInt32Value(&backForwardListState.currentIndex, UInt32(backForwardListState.items.size()) - 1)
            }
        }
        return backForwardListState
    }

    @used
    func restoreFromState(backForwardListState: WebKit.BackForwardListState) {
        guard let page = page.get() else {
            return
        }

        // FIXME: Enable restoring resourceDirectoryURL.
        entries.removeAll()
        let restoredItems = createItemsFromState(backForwardListState, page.identifier())
        let count = restoredItems.size()
        entries.reserveCapacity(count)
        for i in 0..<count {
            // swift-format-ignore: NeverForceUnwrap
            entries.append(itemAtIndexInBackForwardListItemVector(restoredItems, i)!)
        }

        let restoredIndex = Optional(fromCxx: backForwardListState.currentIndex).map({ val in Int(val) })
        if let restoredIndex, restoredIndex < entries.count {
            currentIndex = restoredIndex
        } else {
            // A missing or out-of-range current index would leave the list inconsistent, so restore an empty list instead.
            entries.removeAll()
            currentIndex = nil
        }
        WebKit.LogChannel.BackForward().debugLog
            .log(
                "(Back/Forward) WebBackForwardList \(String(describing: ObjectIdentifier(self)), privacy: .public) restored from state (has \(self.entries.count) entries)"
            )
    }

    @used
    func setItemsAsRestoredFromSession() {
        for entry in entries {
            entry.setWasRestoredFromSession()
        }
    }

    @used
    func setItemsAsRestoredFromSessionIf(functor: WebBackForwardListItemFilter) {
        for entry in entries where functor.pointee(entry) {
            entry.setWasRestoredFromSession()
        }
    }

    func didRemoveItem(item: WebKit.WebBackForwardListItem) {
        item.wasRemovedFromBackForwardList()
        // swift-format-ignore: NeverForceUnwrap
        page.get()!.backForwardRemovedItem(item.mainFrameItem().identifier())

        // rdar://168139870 to clean up use of BUILDING_GTK__ here.
        #if WTF_PLATFORM_COCOA || BUILDING_GTK__
        item.setSnapshot(consuming: WebKit.RefPtrViewSnapshot())
        #endif
    }

    private func itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(
        direction: Direction,
        startingIndex: Int,
        logSkippedItems: Bool = true
    ) -> (item: WebKit.WebBackForwardListItem?, index: Int) {
        if direction == .backward && startingIndex == 0 {
            return (nil, 0)
        }
        let delta =
            switch direction {
            case .backward: -1
            case .forward: 1
            }
        var itemIndex = startingIndex + delta
        if itemIndex >= entries.count {
            return (nil, 0)
        }

        let startingItemResult = itemAtIndexWithoutSkipping(index: startingIndex)
        guard let startingItem = startingItemResult.item else {
            preconditionFailure("Starting item should always exist")
        }

        let maybeItem = itemAtIndexWithoutSkipping(index: itemIndex)

        #if WTF_PLATFORM_COCOA
        if !WTF.linkedOnOrAfterSDKWithBehavior(WTF.SDKAlignedBehavior.UIBackForwardSkipsHistoryItemsWithoutUserGesture) {
            return maybeItem
        }
        #endif

        guard maybeItem.item != nil else {
            return (nil, 0)
        }

        // For example:
        // A -> A#a (no userInteraction) -> B -> B#a (no user interaction) -> B#b (no user interaction)
        // If we're on B and navigate back, we don't want to skip anything and load A#a.
        // However, if we're on A and navigate forward, we do want to skip items and end up on B#b.
        // The forward logic comes later.
        if direction == .backward && !startingItem.wasCreatedByJSWithoutUserInteraction() {
            return maybeItem
        }

        // If every item from this point back to the start of the list was created by JS without user interaction,
        // we ignore them all.
        if direction == .backward && startingItem.wasCreatedByJSWithoutUserInteraction() {
            var innerItem = maybeItem
            while let innerItemUnwrapped = innerItem.item, innerItemUnwrapped.wasCreatedByJSWithoutUserInteraction() {
                guard innerItem.index > 0 else {
                    return (nil, 0)
                }
                innerItem = itemAtIndexWithoutSkipping(index: innerItem.index - 1)
                assert(innerItem.item != nil)
            }
        }

        let (definiteItem, index) = maybeItem
        guard let definiteItem else {
            preconditionFailure("Should have an item by now")
        }
        var item = (item: definiteItem, index: index)

        // For example:
        // Yahoo -> Yahoo#a (no userInteraction) -> Google -> Google#a (no user interaction) -> Google#b (no user interaction)
        // If we are on Google#b and navigate backwards, we want to skip over Google#a and Google, to end up on Yahoo#a.
        // If we are on Yahoo#a and navigate forwards, we want to skip over Google and Google#a, to end up on Google#b.
        let originalItem = item
        while item.item.wasCreatedByJSWithoutUserInteraction() {
            itemIndex += delta
            let (thisItem, thisItemIndex) = itemAtIndexWithoutSkipping(index: itemIndex)
            guard let thisItem else {
                // If there are no more back items that ever had a user gesture, then we should not enable going back.
                // This happens when e.g. a new window is created by JavaScript then client redirects occur that create
                // a sequence of history items, each without user interaction.
                if logSkippedItems {
                    WebKit.LogChannel.Loading().releaseLog
                        .log(
                            "UI Navigation is disabling going back because no more WebBackForwardListItem items in the back list had user interaction"
                        )
                }
                return (nil, 0)
            }
            item = (thisItem, thisItemIndex)

            if logSkippedItems {
                WebKit.LogChannel.Loading().releaseLog
                    .log(
                        "UI Navigation is skipping a WebBackForwardListItem because it was added by JavaScript without user interaction"
                    )
            }
        }

        // We are now on the next item that has user interaction.
        assert(!item.item.wasCreatedByJSWithoutUserInteraction())

        if direction == Direction.backward {
            // If going backwards, skip over next item with user iteraction since this is the one the user
            // thinks they're on. But if the user-gesture item is at the start of history, there is nothing
            // to skip to — the item itself must be the destination.
            if itemIndex == 0 {
                return item
            }
            itemIndex -= 1
            let (thisItem, thisItemIndex) = itemAtIndexWithoutSkipping(index: itemIndex)
            guard let thisItem else {
                return originalItem
            }
            item = (thisItem, thisItemIndex)

            if logSkippedItems {
                WebKit.LogChannel.Loading().releaseLog
                    .log(
                        "UI Navigation is skipping a WebBackForwardListItem that has user interaction because we started on an item that didn't have interaction"
                    )
            }
        } else {
            // If going forward and there are items that we created by JS without user interaction, move forward to the last
            // one in the series.
            var nextItem = itemAtIndexWithoutSkipping(index: itemIndex + 1)
            while case (let unwrappedNextItem?, let index) = nextItem, unwrappedNextItem.wasCreatedByJSWithoutUserInteraction() {
                item = (unwrappedNextItem, index)
                itemIndex += 1
                nextItem = itemAtIndexWithoutSkipping(index: itemIndex + 1)
            }
        }
        return item
    }

    @used
    func goBackItemSkippingItemsWithoutUserGesture() -> WebKit.RefPtrWebBackForwardListItem {
        guard let currentIndex else {
            return WebKit.RefPtrWebBackForwardListItem()
        }
        if currentIndex == 0 {
            return WebKit.RefPtrWebBackForwardListItem()
        }
        return WebKit.RefPtrWebBackForwardListItem(
            itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(direction: Direction.backward, startingIndex: currentIndex).item
        )
    }

    @used
    func goForwardItemSkippingItemsWithoutUserGesture() -> WebKit.RefPtrWebBackForwardListItem {
        guard let currentIndex else {
            return WebKit.RefPtrWebBackForwardListItem()
        }
        if currentIndex >= entries.count {
            return WebKit.RefPtrWebBackForwardListItem()
        }
        return WebKit.RefPtrWebBackForwardListItem(
            itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(direction: Direction.forward, startingIndex: currentIndex).item
        )
    }

    private func canGoToItemAtIndexSkippingItemsWithoutUserGesture(index: Int) -> Bool {
        // Ask the skipping logic whether going back from the next item or forward from the previous item stops on this one.
        // Navigations from items farther away go to it only if one of these does.
        if index + 1 < entries.count {
            let result = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(
                direction: .backward,
                startingIndex: index + 1,
                logSkippedItems: false
            )
            if result.item != nil && result.index == index {
                return true
            }
        }
        guard index > 0 else {
            return false
        }
        let result = itemStartingAtIndexSkippingItemsAddedByJSWithoutUserGesture(
            direction: .forward,
            startingIndex: index - 1,
            logSkippedItems: false
        )
        return result.item != nil && result.index == index
    }

    @used
    func findFrameStateInItem(
        itemID: WebCore.BackForwardItemIdentifier,
        parentFrameID: WebCore.FrameIdentifier,
        childFrameID: WebCore.FrameIdentifier,
        childFrameIndex: UInt64,
        childFrameName: WTF.String
    ) -> WebKit.RefPtrFrameState {
        guard let targetItem = entryForID(itemID) else {
            return WebKit.RefPtrFrameState()
        }
        // FIXME: After session restore, the back/forward list's frame identifiers don't match
        // the current WebView's frames because the original identifiers are unavailable.
        // Fall back to the mainFrameItem if the parentFrameID isn't found.
        // This only works correctly for direct children of the main frame; nested frames
        // (e.g., subframe > nestedframe) will get the wrong FrameState.
        let parentFrameItem = targetItem.mainFrameItem().childItemForFrameID(parentFrameID) ?? targetItem.mainFrameItem()
        var childFrameItem = parentFrameItem.childItemForFrameID(childFrameID)
        if childFrameItem == nil {
            // The identifier is absent after session restore or cross-site child-frame recreation
            if childFrameName.isEmpty() {
                childFrameItem = parentFrameItem.childItemAtIndex(childFrameIndex)
            } else {
                childFrameItem = parentFrameItem.childItemForFrameName(childFrameName)
            }
        }
        guard let childFrameItem else {
            return WebKit.RefPtrFrameState()
        }
        return WebKit.RefPtrFrameState(getFrameState(childFrameItem))
    }

    @used
    func loggingString() -> Swift.String {
        var result =
            "\nWebBackForwardList \(ObjectIdentifier(self)) - \(entries.count) entries, has current index \(currentIndex != nil ? "YES" : "NO") (\(currentIndex ?? 0))\n"

        for (i, entry) in entries.enumerated() {
            let prefix = (currentIndex == i) ? " * " : " - "
            result += prefix + (String(entry.loggingString()) ?? "")
        }

        return result
    }

    private func addChildItem(
        parentFrameID: WebCore.FrameIdentifier,
        frameState: WebKit.RefFrameState
    ) -> WebCore.BackForwardItemIdentifier? {
        guard let currentItem = currentEntry() else {
            return nil
        }
        guard let parentItem = currentItem.mainFrameItem().childItemForFrameID(parentFrameID) else {
            return nil
        }
        parentItem.setChild(consuming: frameState)
        return currentItem.identifier()
    }

    func setBackForwardItemIdentifier(frameState: WebKit.FrameState, itemID: WebCore.BackForwardItemIdentifier) {
        setFrameStateBackForwardItemIdentifier(frameState, itemID)
    }

    private func completeFrameStateForNavigation(
        navigatedFrameState: WebKit.FrameState,
        process: WebKit.WebProcessProxy,
        page: WebKit.WebPageProxy
    ) -> WebKit.FrameState? {
        guard let currentItem = currentEntry() else {
            return navigatedFrameState
        }
        guard let navigatedFrameID = Optional(fromCxx: navigatedFrameState.frameID) else {
            return navigatedFrameState
        }
        #if compiler(>=6.4)
        let hasItemID = Bool(fromCxx: navigatedFrameState.itemID)
        #else
        let hasItemID = navigatedFrameState.itemID.__convertToBool()
        #endif
        guard hasItemID else {
            return navigatedFrameState
        }
        let mainFrameItem = currentItem.mainFrameItem()
        guard let existingFrameItem = mainFrameItem.childItemForFrameID(navigatedFrameID),
            let existingFrameState = getFrameState(existingFrameItem)
        else {
            return navigatedFrameState
        }

        let isSameDocumentNavigation =
            navigatedFrameState.documentSequenceNumber != 0
            && existingFrameState.documentSequenceNumber == navigatedFrameState.documentSequenceNumber
        if !isSameDocumentNavigation, let mainFrameID = Optional(fromCxx: mainFrameItem.frameID()),
            contentsMatch(mainFrameID, navigatedFrameID)
        {
            return navigatedFrameState
        }

        let frameStateRef = currentItem.copyMainFrameStateWithChildren()
        let frameState = frameStateRef.ptr()
        setBackForwardItemIdentifier(frameState: frameState, itemID: navigatedFrameState.itemID.pointee)
        if isSameDocumentNavigation {
            guard mergeFrameStateForSameDocumentNavigation(frameState, navigatedFrameState, process, page) else {
                return nil
            }
        } else {
            frameState.replaceChildFrameState(consuming: WebKit.RefFrameState(navigatedFrameState))
        }
        return frameState
    }

    private func messageCheckItemURLs(
        frameState: WebKit.RefFrameState,
        process: WebKit.RefWebProcessProxy,
        depth: UInt32 = 0
    ) throws(InvalidMessage) {
        try messageCheck { depth < maxFrameStateDepthForMessageCheck() }

        // 'nil' works around rdar://162310543
        // Safety: it's OK to pass a null pointer to these two functions; in fact it's the default
        let itemURL = unsafe WTF.URL(frameState.ptr().urlString.impl(), nil)
        let itemOriginalURL = unsafe WTF.URL(frameState.ptr().originalURLString.impl(), nil)

        #if WTF_PLATFORM_COCOA
        #if WTF_PLATFORM_MAC
        let doMessageChecks =
            WTF.linkedOnOrAfterSDKWithBehavior(WTF.SDKAlignedBehavior.PushStateFilePathRestriction)
            && !WTF.MacApplication.isMimeoPhotoProject()
        #else
        let doMessageChecks =
            WTF.linkedOnOrAfterSDKWithBehavior(WTF.SDKAlignedBehavior.PushStateFilePathRestriction)
        #endif
        if doMessageChecks { // corresponds to the first 'if' condition in C++ messageCheckItemURLs
            try messageCheck {
                !itemURL.protocolIsFile() || process.ptr().wasPreviouslyApprovedFileURL(itemURL)
            }
            try messageCheck {
                !itemOriginalURL.protocolIsFile() || process.ptr().wasPreviouslyApprovedFileURL(itemOriginalURL)
            }
        }
        #endif

        let childCount = frameStateChildCount(frameState.ptr())
        for i in 0..<childCount {
            // swift-format-ignore: NeverForceUnwrap
            let child = frameStateChildAtIndex(frameState.ptr(), i)!
            try messageCheckItemURLs(frameState: WebKit.RefFrameState(child), process: process, depth: depth + 1)
        }
    }

    @used
    func backForwardAddItemShared(
        connection: IPC.Connection,
        navigatedFrameState: WebKit.RefFrameState,
        browsingContextGroup: WebKit.BrowsingContextGroup
    ) {
        // Also reached from C++ (WebPageProxy::backForwardAddItemShared), so this rather than
        // the caller is the catch site.
        dispatchMessage(on: connection) { () throws(InvalidMessage) in
            try addItemInternal(
                connection: connection,
                navigatedFrameState: navigatedFrameState,
                browsingContextGroup: browsingContextGroup
            )
        }
    }

    private func addItemInternal(
        connection: IPC.Connection,
        navigatedFrameState: WebKit.RefFrameState,
        browsingContextGroup: WebKit.BrowsingContextGroup
    ) throws(InvalidMessage) {
        let process = WebKit.WebProcessProxy.fromConnection(connection)

        #if compiler(>=6.4)
        let hasItemID = Bool(fromCxx: navigatedFrameState.ptr().itemID)
        let hasFrameItemID = Bool(fromCxx: navigatedFrameState.ptr().frameItemID)
        #else
        let hasItemID = navigatedFrameState.ptr().itemID.__convertToBool()
        let hasFrameItemID = navigatedFrameState.ptr().frameItemID.__convertToBool()
        #endif

        try messageCheck {
            !hasItemID
                || contentsMatch(navigatedFrameState.ptr().itemID.pointee.processIdentifier(), process.ptr().coreProcessIdentifier())
        }
        try messageCheck {
            !hasFrameItemID
                || contentsMatch(
                    navigatedFrameState.ptr().frameItemID.pointee.processIdentifier(),
                    process.ptr().coreProcessIdentifier()
                )
        }

        try messageCheckItemURLs(frameState: navigatedFrameState, process: process)

        WebKit.WebBackForwardListFrameItem.setHostingSite(navigatedFrameState.ptr(), process.ptr(), browsingContextGroup)

        let navigatedFrameID = navigatedFrameState.ptr().frameID
        let targetFrame = WebKit.WebFrameProxy.webFrame(navigatedFrameID)

        guard let targetFrame else {
            return
        }

        let listPage = page.get()
        let framePage = targetFrame.page()
        let pagesMatch: Bool
        if let framePage, let listPage {
            // We can't use == here due to rdar://162357139
            pagesMatch = contentsMatch(framePage.identifier(), listPage.identifier())
        } else {
            pagesMatch = framePage == nil && listPage == nil
        }

        try messageCheck { pagesMatch }

        if targetFrame.isPendingInitialHistoryItem() {
            targetFrame.setIsPendingInitialHistoryItem(false)
            if let parent = targetFrame.parentFrame() {
                // The child now has the identifier of the item it was added to. Updates from the frame's process have to
                // carry it to find the child.
                if let itemID = addChildItem(parentFrameID: parent.frameID(), frameState: navigatedFrameState) {
                    sendDidAddHistoryItemToBackForwardItem(process.ptr(), targetFrame.frameID(), navigatedFrameState.ptr(), itemID)
                }
            }
            return
        }

        guard let webPageProxy = page.get() else {
            return
        }

        guard
            let completedFrameState = completeFrameStateForNavigation(
                navigatedFrameState: navigatedFrameState.ptr(),
                process: process.ptr(),
                page: webPageProxy
            )
        else {
            return
        }

        let item = WebKit.WebBackForwardListItem
            .create(
                consuming: WebKit.RefFrameState(completedFrameState),
                webPageProxy.identifier(),
                navigatedFrameID,
                browsingContextGroup
            )
            .ptr()
        item.setResourceDirectoryURL(consuming: webPageProxy.currentResourceDirectoryURL())
        var enhancedSecurity = process.ptr().enhancedSecurity()
        if !targetFrame.isMainFrame() && webPageProxy.preferences().siteIsolationSharedProcessEnhancedSecurityEnabled(),
            let mainFrame = webPageProxy.mainFrame()
        {
            enhancedSecurity = frameProcessEnhancedSecurity(mainFrame)
        }
        item.setEnhancedSecurity(enhancedSecurity)
        addItem(newItem: item)
    }

    // IPCs from here on

    // The Swift counterpart of WebBackForwardList::didReceiveProvisionalMessage in the C++ implementation.
    // ProvisionalPageProxy wraps its dispatch of provisional BackForwardUpdateItem messages with
    // setHandlingProvisionalMessage(true)/(false) so backForwardUpdateItem can skip the file: URL message check.
    @used
    func setHandlingProvisionalMessage(_ handling: Bool) {
        handlingProvisionalMessage = handling
    }

    @MainActor
    func backForwardAddItem(connection: IPC.Connection, navigatedFrameState: WebKit.RefFrameState) throws(InvalidMessage) {
        if let page = page.get() {
            try addItemInternal(
                connection: connection,
                navigatedFrameState: navigatedFrameState,
                browsingContextGroup: page.browsingContextGroup()
            )
        }
    }

    @MainActor
    func backForwardSetChildItem(
        connection: IPC.Connection,
        frameItemID: WebCore.BackForwardFrameItemIdentifier,
        frameState: WebKit.RefFrameState
    ) throws(InvalidMessage) {
        let process = WebKit.WebProcessProxy.fromConnection(connection)
        try messageCheckItemURLs(frameState: frameState, process: process)

        guard let item = currentEntry() else {
            return
        }

        if let page = page.get() {
            WebKit.WebBackForwardListFrameItem.setHostingSite(frameState.ptr(), process.ptr(), page.browsingContextGroup())
        }

        if let frameItem = WebKit.WebBackForwardListFrameItem.itemForID(item.identifier(), frameItemID) {
            frameItem.setChild(consuming: frameState)
        }
    }

    @MainActor
    func backForwardClearChildren(
        connection: IPC.Connection,
        itemID: WebCore.BackForwardItemIdentifier,
        frameItemID: WebCore.BackForwardFrameItemIdentifier
    ) {
        if let frameItem = WebKit.WebBackForwardListFrameItem.itemForID(itemID, frameItemID) {
            frameItem.clearChildren()
        }
    }

    @MainActor
    func backForwardUpdateItem(connection: IPC.Connection, frameState: WebKit.RefFrameState) throws(InvalidMessage) {
        let process = WebKit.WebProcessProxy.fromConnection(connection)

        // In the case of a process swap, the `backForwardUpdateItem` message can be received from the old process,
        // and therefore present an unexpected file: URL.
        // We can safely skip the message check in these cases.
        if !handlingProvisionalMessage {
            try messageCheckItemURLs(frameState: frameState, process: process)
        }

        #if compiler(>=6.4)
        let hasItemID = Bool(fromCxx: frameState.ptr().itemID)
        let hasFrameItemID = Bool(fromCxx: frameState.ptr().frameItemID)
        #else
        let hasItemID = frameState.ptr().itemID.__convertToBool()
        let hasFrameItemID = frameState.ptr().frameItemID.__convertToBool()
        #endif

        guard hasItemID && hasFrameItemID else {
            return
        }

        let itemID = frameState.ptr().itemID.pointee
        let frameItemID = frameState.ptr().frameItemID.pointee
        guard let frameItem = WebKit.WebBackForwardListFrameItem.itemForID(itemID, frameItemID) else {
            return
        }
        guard let item = frameItem.backForwardListItem() else {
            return
        }
        guard let webPageProxy = page.get() else {
            return
        }

        // We can't use == here due to rdar://162357139
        try messageCheck {
            contentsMatch(webPageProxy.identifier(), item.pageID()) && contentsMatch(itemID, item.identifier())
        }
        let oldFrameID = frameItem.frameID()
        WebKit.WebBackForwardListFrameItem.setHostingSite(frameState.ptr(), process.ptr(), webPageProxy.browsingContextGroup())
        frameItem.updateFrameStatePayload(consuming: frameState)
        let newFrameID = frameItem.frameID()
        if let oldFrameID = Optional(fromCxx: oldFrameID) {
            if let newFrameID = Optional(fromCxx: newFrameID) {
                if !contentsMatch(oldFrameID, newFrameID) {
                    updateFrameIdentifier(oldFrameID: oldFrameID, newFrameID: newFrameID)
                }
            }
        }

        webPageProxy.updateCanGoBackAndForward()
    }

    @used
    func updateFrameIdentifier(oldFrameID: WebCore.FrameIdentifier, newFrameID: WebCore.FrameIdentifier) {
        for entry in entries {
            entry.updateFrameID(oldFrameID, newFrameID)
        }
    }

    @used
    func replaceFrameStateForChild(
        item: WebKit.WebBackForwardListItem,
        frameID: WebCore.FrameIdentifier,
        newFrameState: WebKit.RefFrameState
    ) {
        guard let targetFrameItem = item.mainFrameItem().childItemForFrameID(frameID) else {
            return
        }

        targetFrameItem.updateFrameStatePayload(consuming: newFrameState)
    }

    @MainActor
    func backForwardGoToItem(connection: IPC.Connection, itemID: WebCore.BackForwardItemIdentifier) throws(InvalidMessage) {
        // On process swap, we tell the previous process to ignore the load, which causes it to restore its current back forward item to its previous
        // value. Since the load is really going on in a new provisional process, we want to ignore such requests from the committed process.
        // The first message naming the target of a main frame traversal the UI process dispatched to the sender is
        // that traversal's answer, not such a restore, so accept it even with a provisional page.
        if let webPageProxy = page.get() {
            let answersDispatchedTraversal = webPageProxy.takeCursorMoveForDispatchedTraversal(connection, itemID)
            if webPageProxy.hasProvisionalPage() && !answersDispatchedTraversal {
                return
            }
        }

        try goToItemInternal(itemID: itemID)
    }

    @MainActor
    func backForwardListContainsItem(
        connection: IPC.Connection,
        itemID: WebCore.BackForwardItemIdentifier
    ) -> Bool {
        entryForID(itemID) != nil
    }

    @used
    // Also reached from C++ (WebPageProxy::backForwardGoToItemShared), so this rather than the
    // caller is the catch site.
    func backForwardGoToItemShared(connection: IPC.Connection, itemID: WebCore.BackForwardItemIdentifier) {
        do {
            try goToItemInternal(itemID: itemID)
        } catch {
            markMessageInvalid(error, on: connection)
        }
    }

    private func goToItemInternal(itemID: WebCore.BackForwardItemIdentifier) throws(InvalidMessage) {
        if let webPageProxy = page.get() {
            try messageCheck { !WebKit.isInspectorPage(webPageProxy) }
        }

        if let item = entryForID(itemID) {
            // Mirror of the C++ backForwardGoToItemShared guard (webkit.org/b/318728): ignore an index
            // move opposite to the in-flight traversal direction so a stale split leg can't clobber it.
            if let webPageProxy = page.get(), let priorCurrentIndex = currentIndex,
                let targetIndex = entries.firstIndex(where: { $0 === item })
            {
                let direction = webPageProxy.inFlightTraversalDirection()
                if (direction < 0 && targetIndex > priorCurrentIndex) || (direction > 0 && targetIndex < priorCurrentIndex) {
                    return
                }
            }
            goToItem(item: item)
        }
    }

    // Not a message check: a subframe process may name the main frame, which it does not host, and a
    // frame can be destroyed while a synchronous request naming it is in flight.
    private func frameOnPage(_ frameID: WebCore.FrameIdentifier) -> WebKit.WebFrameProxy? {
        guard let webPageProxy = page.get(), let frame = webFrameForFrameID(frameID), let framePage = frame.page() else {
            return nil
        }
        // We can't use == here due to rdar://162357139
        guard contentsMatch(framePage.identifier(), webPageProxy.identifier()) else {
            return nil
        }
        return frame
    }

    @MainActor
    func backForwardAllItems(
        connection: IPC.Connection,
        frameID: WebCore.FrameIdentifier
    ) -> WebKit.VectorRefFrameState {
        guard let webPageProxy = page.get(), frameOnPage(frameID) != nil else {
            return WebKit.VectorRefFrameState()
        }

        let process = WebKit.WebProcessProxy.fromConnection(connection)
        var frameStates: [WebKit.FrameState] = []
        for item in entries {
            if let frameItem = item.mainFrameItem().childItemForFrameID(frameID) {
                frameStates.append(frameItem.copyFrameStateWithChildrenForProcess(webPageProxy, process.ptr()).ptr())
            }
        }
        return WebKit.VectorRefFrameState(frameStates.lazy.map { WebKit.RefFrameState($0) })
    }

    @MainActor
    func backForwardItemAtIndexForWebContent(
        connection: IPC.Connection,
        delta: Int32,
        frameID: WebCore.FrameIdentifier
    ) throws(InvalidMessage) -> WebKit.RefPtrFrameState {
        try itemAtIndexForWebContent(connection: connection, delta: delta, frameID: frameID)
    }

    private func itemAtIndexForWebContent(
        connection: IPC.Connection,
        delta: Int32,
        frameID: WebCore.FrameIdentifier
    ) throws(InvalidMessage) -> WebKit.RefPtrFrameState {
        try messageCheck { delta != Int32.min }

        guard let webPageProxy = page.get(), let frame = frameOnPage(frameID) else {
            return WebKit.RefPtrFrameState()
        }

        let delta = Int(delta)
        guard let item = entryAtDeltaFromCurrentIndex(delta: delta, allowSkipping: false) else {
            return WebKit.RefPtrFrameState()
        }
        let process = WebKit.WebProcessProxy.fromConnection(connection)
        guard let frameItem = item.mainFrameItem().childItemForFrameID(frameID) else {
            // Entries can lack the main frame's current ID (after session restore or a process swap).
            guard frame.isMainFrame() else {
                return WebKit.RefPtrFrameState()
            }
            return WebKit.RefPtrFrameState(item.mainFrameItem().copyFrameStateWithChildrenForProcess(webPageProxy, process.ptr()).ptr())
        }
        return WebKit.RefPtrFrameState(frameItem.copyFrameStateWithChildrenForProcess(webPageProxy, process.ptr()).ptr())
    }

    @MainActor
    func backForwardListCounts(
        connection: IPC.Connection
    ) -> WebKit.WebBackForwardListCounts {
        rawCounts()
    }
}

#endif // ENABLE_BACK_FORWARD_LIST_SWIFT
