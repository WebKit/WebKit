# Review: [WebKit/WebKit#85822](https://github.com/WebKit/WebKit/pull/85822)

**Title:** `RemoteLayerBackingStore mixes WebContent and UI process code in Shared/`  
**Author:** `rr-codes`  
**Commit:** `6e80f40af0ce5aded6db5cf9cba383736bf7132d`  
**Tracking:** [bugs.webkit.org/show_bug.cgi?id=336834](https://bugs.webkit.org/show_bug.cgi?id=336834) · rdar://195582860  
**Verdict:** Request changes

---

## Summary

The split is clean, well-scoped, and preserves behavior: moving `RemoteLayerBackingStore` and `RemoteLayerBackingStoreCollection` to `WebProcess/WebPage/RemoteLayerTree/`, extracting `RemoteLayerBackingStoreProperties` in `Shared/RemoteLayerTree/`, and turning the CALayer/`WKSeparatedImageView` apply path into free functions in `UIProcess/RemoteLayerTree/` directly follows the pattern established in `330987@main`.

The `RemoteLayerBackingStoreBase` design is also sound: its private constructor friending only `final class RemoteLayerBackingStore` enforces the single-subclass invariant for `downcast<RemoteLayerBackingStore>`, and deleting `std::unique_ptr<RemoteLayerBackingStoreBase>` still dispatches through the multiple-inheritance deleting-destructor thunk (`_ZThn...D0Ev`) with the adjusted `this` pointer into `RemoteLayerBackingStore`'s C++20 destroying `operator delete` (`WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR`).

Before landing, there are **three substantive items** (a `CheckedPtr` regression in the transaction encoder, avoidable `@nonARC` + unified-source bundle churn, and 13 `check-webkit-style` errors failing EWS) plus a few minor cleanups.

---

## Substantive Issues & Suggestions

### 1. Keep `CheckedPtr` in `RemoteLayerTreeTransaction.mm` via `AbstractCanMakeCheckedPtr`
- **Locations:**
  - `Source/WebKit/Shared/RemoteLayerTree/RemoteLayerBackingStoreBase.h`
  - `Source/WebKit/Shared/RemoteLayerTree/RemoteLayerTreeTransaction.mm:498`
- **Problem:** `ArgumentCoder<WebKit::RemoteLayerBackingStoreOrProperties>::encode()` downgrades `CheckedPtr store = instance.store.get();` to a raw pointer `auto* store = instance.store.get();` because `RemoteLayerBackingStoreBase` does not expose the `CheckedPtr` interface. That drops `CheckedPtr` coverage across `store->hasFrontBuffer()` and `encoder << *store` (which invokes `RemoteLayerBackingStore::encode()` → `displayListHandle()` → `m_layer->owner()`).
- **Fix:** Have `RemoteLayerBackingStoreBase` inherit from `AbstractCanMakeCheckedPtr` (`#include <wtf/AbstractCanMakeCheckedPtr.h>`). `RemoteLayerBackingStore` already inherits from `CanMakeCheckedPtr<RemoteLayerBackingStore>` and already implements all five `final` virtual overrides (`checkedPtrCount`, `checkedPtrCountWithoutThreadCheck`, `incrementCheckedPtrCount`, `decrementCheckedPtrCount`, `setDidBeginCheckedPtrDeletion`) for `ImageBufferSetClient` (`Source/WebKit/WebProcess/WebPage/RemoteLayerTree/RemoteLayerBackingStore.h:80-84`). Multiple inheritance alongside `ImageBufferSetClient : public AbstractCanMakeCheckedPtr` works cleanly with `CheckedPtr<RemoteLayerBackingStoreBase>`, `CheckedPtr<ImageBufferSetClient>`, and `CheckedPtr<RemoteLayerBackingStore>`, requiring no extra overrides on `RemoteLayerBackingStore` while keeping `CheckedPtr store = instance.store.get();` in `RemoteLayerTreeTransaction.mm`.

### 2. Avoid adding new `@nonARC` files and bumping `UnifiedSourceNonARCMmFileCount` (80 → 85)
- **Locations:**
  - `Source/WebKit/Shared/RemoteLayerTree/RemoteLayerBackingStoreProperties.mm`
  - `Source/WebKit/UIProcess/RemoteLayerTree/RemoteLayerBackingStorePropertiesUIProcess.mm`
  - `Source/WebKit/SourcesCocoa.txt`
  - `Source/WebKit/Scripts/generate-unified-sources.sh`
  - `Source/WebKit/UnifiedSources-output.xcfilelist`
  - `Source/WebKit/WebKit.xcodeproj/project.pbxproj`
- **Problem:** Both new implementation files were added as `@nonARC` `.mm` files, pushing the non-ARC unified source bundle count past 80 and requiring bumping `UnifiedSourceNonARCMmFileCount` to 85 plus adding `UnifiedSource81..85-nonARC.mm` across the xcfilelist and Xcode project.
  1. `RemoteLayerBackingStoreProperties.mm` is 100% pure C++ (no Objective-C syntax, types, or Cocoa headers). Making it `RemoteLayerBackingStoreProperties.cpp` (with `#include`) matches its siblings `RemoteScrollingCoordinatorTransaction.cpp` and `RemoteScrollingUIState.cpp`.
  2. `RemoteLayerBackingStorePropertiesUIProcess.mm` uses `RetainPtr` and `bridge_id_cast` with no manual retain/release calls, and sibling files in `UIProcess/RemoteLayerTree/` (`RemoteAnimationVisibility.mm`, `RemoteLayerTreeFindOverlay.mm`) already build with ARC enabled.
- **Fix:** Rename `RemoteLayerBackingStoreProperties.mm` to `.cpp` and drop `@nonARC` from `RemoteLayerBackingStorePropertiesUIProcess.mm`. That leaves the net `@nonARC` file count unchanged and removes all of the `UnifiedSource81..85-nonARC.mm` build-file churn.

### 3. Fix the 13 `check-webkit-style` errors failing EWS
Preexisting code was flagged because the files were newly added/moved:
- `Source/WebKit/UIProcess/RemoteLayerTree/RemoteLayerBackingStorePropertiesUIProcess.mm`:
  - Lines 110, 116, 133: extra space before `(` in lambdas (`[&] (` → `[&](`).
  - Line 134: `ASSERT_NOT_REACHED();` fallthrough in the `DynamicContentScalingDisplayList` case (`[security/assertion_fallthrough]`; use `RELEASE_ASSERT_NOT_REACHED();` or `return;`).
  - Line 195: remove `else` after `return true;` (`[readability/control_flow]`).
- `Source/WebKit/WebProcess/WebPage/RemoteLayerTree/RemoteLayerBackingStore.mm`:
  - Lines 405, 430, 444, 453, 488: omit `.get()` in `Ref layer = m_layer.get();` (`[readability/redundant_get]`).
  - Line 411: omit `()` in `[&]() {` (`[readability/lambda_parens]`).
  - Lines 438, 486: trailing whitespace (`[whitespace/end_of_line]`).

---

## Minor / Polish

- **Missing `LIFETIME_BOUND` on `PlatformCALayerRemote::backingStore()` (`Source/WebKit/WebProcess/WebPage/RemoteLayerTree/PlatformCALayerRemote.h`):** Annotate as `RemoteLayerBackingStore* backingStore() const LIFETIME_BOUND;` to match `properties()` directly above it.
- **`RemoteLayerBackingStoreProperties` accessors & initialization (`Source/WebKit/Shared/RemoteLayerTree/RemoteLayerBackingStoreProperties.h`):**
  - `displayListBufferHandle()` is only moved out once in `applyBackingStoreToNode()`, so `takeDisplayListBufferHandle()` avoids exposing a mutable reference (unlike `bufferHandle()`, where `lookupCachedBuffer()` conditionally consumes only the `MachSendRight` alternative and leaves `ShareableBitmap::Handle` for `applyBackingStoreToNode()`).
  - Carryover cleanup: remove stray trailing semicolons on `bufferHandle() const` and `contentsFrameIdentifier() const`, make `bufferSetIdentifier()` `const`, and give `m_type` a default member initializer (e.g., `{ RemoteLayerBackingStoreType::Bitmap }`) so default-constructed instances don't leave it uninitialized.
- **Unused imports/forward declarations left behind in `RemoteLayerBackingStore.{h,mm}`:** `<QuartzCore/QuartzCore.h>`, `<WebCore/IOSurface.h>`, `<WebCore/ShareableBitmap.h>`, `<WebCore/WebCoreCALayerExtras.h>`, `<pal/spi/cocoa/QuartzCoreSPI.h>`, `<wtf/cocoa/TypeCastsCocoa.h>`, and `OBJC_CLASS CALayer;` were only used by `RemoteLayerBackingStoreProperties` and can be removed.
- **Xcode `Headers` build phase consistency (`Source/WebKit/WebKit.xcodeproj/project.pbxproj`):** `RemoteLayerBackingStoreProperties.h` and `RemoteLayerBackingStorePropertiesUIProcess.h` were added to `PBXHeadersBuildPhase`, whereas `RemoteLayerBackingStoreBase.h` was only added to `PBXFileReference`/`PBXGroup` (harmless since Xcode's project headermap indexes project headers either way, just inconsistent across the three new headers).

---

## EWS Status (at review time on `6e80f40a`)

- **Green:** `webkitpy`, `mac-cmake-debug`, `ios-sim-cmake`, `wpe`, `gtk`, `gtk3-gcc`
- **Red:** `style` (13 errors listed in #3 above)
- **In progress / queued:** `ios`, `mac`, `vision`, `vision-sim`, `tv`, `watch`, `watch-sim`, `ios-apple`, `mac-apple`, `vision-apple`, `ios-safer-cpp`, `mac-safer-cpp`, `win`, `win-tests`, `playstation`, and WK2/API test queues — wait for Xcode builds and Safer C++ queues to go green before r+.
