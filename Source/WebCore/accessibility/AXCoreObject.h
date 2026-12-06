/*
 * Copyright (C) 2019-2025 Apple Inc. All rights reserved.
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

#pragma once

#include <WebCore/AXID.h>
#include <WebCore/AXStitchGroup.h>
#include <WebCore/AXTextRun.h>
#include <WebCore/AccessibilityRole.h>
#include <WebCore/AffineTransform.h>
#include <WebCore/CharacterRange.h>
#include <WebCore/Color.h>
#include <WebCore/ColorConversion.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/HTMLTextFormControlElement.h>
#include <WebCore/InputType.h>
#include <WebCore/LayoutRect.h>
#include <WebCore/LocalFrameLoaderClient.h>
#include <WebCore/LocalizedStrings.h>
#include <WebCore/NodeName.h>
#include <WebCore/SimpleRange.h>
#include <WebCore/TextChecking.h>
#include <WebCore/TextIteratorBehavior.h>
#include <WebCore/VisibleSelection.h>
#include <WebCore/Widget.h>
#include <wtf/HashSet.h>
#include <wtf/ObjectIdentifier.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/Platform.h>
#include <wtf/ProcessID.h>
#include <wtf/RefCounted.h>
#include <wtf/ThreadSafeRefCounted.h>
#include <wtf/ThreadSafeWeakPtr.h>
#include <wtf/WallTime.h>
#include <wtf/threads/BinarySemaphore.h>

#if PLATFORM(WIN)
#include "AccessibilityObjectWrapperWin.h"
#include "COMPtr.h"
#endif

#if USE(ATSPI)
#include "AccessibilityObjectAtspi.h"
#endif

#if PLATFORM(COCOA)
OBJC_CLASS WebAccessibilityObjectWrapper;
typedef WebAccessibilityObjectWrapper AccessibilityObjectWrapper;
typedef struct _NSRange NSRange;
typedef const struct __AXTextMarker* AXTextMarkerRef;
typedef const struct __AXTextMarkerRange* AXTextMarkerRangeRef;
typedef const struct __CTFont* CTFontRef;
OBJC_CLASS NSAttributedString;
OBJC_CLASS NSMutableAttributedString;
#elif USE(ATSPI)

namespace WebCore {
class AccessibilityObjectAtspi;
}

typedef WebCore::AccessibilityObjectAtspi AccessibilityObjectWrapper;

#elif PLATFORM(PLAYSTATION) || PLATFORM(HAIKU)
class AccessibilityObjectWrapper : public RefCounted<AccessibilityObjectWrapper> { };
#else
class AccessibilityObjectWrapper;
#endif

namespace WTF {
class TextStream;
}

namespace WebCore {

class AXCoreObject;
class AXObjectCache;
class AXTextMarker;
class AXTextMarkerRange;
class AccessibilityScrollView;
class Document;
class Element;
class LocalFrame;
class LocalFrameView;
class Node;
class Page;
class Path;
class QualifiedName;
class RenderObject;
class ScrollView;
class SharedBuffer;

struct AccessibilitySearchCriteria;
struct AccessibilityText;
struct CharacterRange;
struct ScrollRectToVisibleOptions;

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
struct ModelPlayerAccessibilityChildren;
#endif

namespace Style {
struct SpeakAs;
}

enum class ClickHandlerFilter : bool {
    ExcludeBody,
    IncludeBody,
};

enum class PreSortedObjectType : uint8_t { LiveRegion, WebArea };

struct AXImageDataParameters {
    static constexpr unsigned maxDimension = 2000;

    unsigned resizeWidth { 0 };
    unsigned resizeHeight { 0 };
    unsigned left { 0 };
    unsigned top { 0 };
    unsigned width { 0 };
    unsigned height { 0 };
};

enum class DateComponentsType : uint8_t;

enum class AXAncestorFlag : uint8_t {
    // When the flags aren't initialized, it means the object hasn't been inserted into the tree,
    // and thus we haven't set any of these ancestry flags.
    FlagsInitialized = 1 << 0,
    IsInDescriptionListDetail = 1 << 1,
    IsInDescriptionListTerm = 1 << 2,
    IsInCell = 1 << 3,
    IsInRow = 1 << 4,

    // Bit 5 is free.
};

enum class AccessibilityDetachmentType { CacheDestroyed, ElementDestroyed, ElementChanged };

enum class AccessibilityConversionSpace { Screen, Page };

// FIXME: This should be replaced by AXDirection (or vice versa).
enum class AccessibilitySearchDirection : uint8_t {
    Next = 1,
    Previous,
};

enum class AccessibilityTextSource {
    Alternative,
    Children,
    Summary,
    Help,
    Visible,
    TitleTag,
    Placeholder,
    LabelByElement,
    Title,
    Subtitle,
    Action,
    Heading,
};

using AXEditingStyleValueVariant = Variant<RefPtr<StringImpl>, bool, int>;

enum class AccessibilityObjectInclusion : uint8_t {
    IncludeObject,
    IgnoreObject,
    DefaultBehavior,
};

enum class AccessibilityCurrentState : uint8_t { False, True, Page, Step, Location, Date, Time };

enum class AccessibilityPopupValue : uint8_t {
    False,
    True,
    Menu,
    Listbox,
    Tree,
    Grid,
    Dialog,
};

enum class AccessibilityButtonState {
    Off = 0,
    On,
    Mixed,
};

enum class AXDirection : bool { Next, Previous };

// Controls what traverseDescendantsIncludingIgnored() does after visiting a descendant.
enum class AXTraversalResult : uint8_t {
    SkipSubtree, // Advance to this descendant's next sibling; do not descend into its children.
    Descend, // Descend into this descendant's children (if any).
    Stop, // End the traversal immediately.
};

enum class AccessibilitySortDirection {
    // It's important that Invalid is the first entry, as that means it is the "default value"
    // according to AXIsolatedObject::setProperty, and thus won't be cached unless it's something
    // other than Invalid.
    Invalid,
    None,
    Ascending,
    Descending,
    Other,
};

enum class AccessibilitySearchTextStartFrom {
    Begin, // Search from the beginning of the element.
    Selection, // Search from the position of the current selection.
    End // Search from the end of the element.
};

enum class AccessibilitySearchTextDirection {
    Forward, // Occurrence after the starting range.
    Backward, // Occurrence before the starting range.
    Closest, // Closest occurrence to the starting range, whether after or before.
    All // All occurrences
};

struct AccessibilitySearchTextCriteria {
    Vector<RefPtr<StringImpl>> searchStrings; // Text strings to search for.
    AccessibilitySearchTextStartFrom start;
    AccessibilitySearchTextDirection direction;

    AccessibilitySearchTextCriteria()
        : start(AccessibilitySearchTextStartFrom::Selection)
        , direction(AccessibilitySearchTextDirection::Forward)
    { }

    RefPtr<StringImpl> debugDescription() const
    {
        RefPtr<StringImpl> startFrom;
        switch (start) {
        case AccessibilitySearchTextStartFrom::Begin:
            startFrom = "begin"_si;
            break;
        case AccessibilitySearchTextStartFrom::Selection:
            startFrom = "selection"_si;
            break;
        case AccessibilitySearchTextStartFrom::End:
            startFrom = "end"_si;
            break;
        }

        RefPtr<StringImpl> directionString;
        switch (direction) {
        case AccessibilitySearchTextDirection::Forward:
            directionString = "forward"_si;
            break;
        case AccessibilitySearchTextDirection::Backward:
            directionString = "backward"_si;
            break;
        case AccessibilitySearchTextDirection::Closest:
            directionString = "closest"_si;
            break;
        case AccessibilitySearchTextDirection::All:
            directionString = "all"_si;
            break;
        }

        StringBuilder allSearchStrings;
        for (unsigned i = 0; i < searchStrings.size(); i++) {
            allSearchStrings.append(searchStrings[i]);
            if (i != searchStrings.size() - 1)
                allSearchStrings.append(", "_s);
        }

        return makeString(
            "starting from "_s, startFrom, ", "_s,
            "with direction "_s, directionString, ", "_s,
            "seeking strings: {"_s, allSearchStrings.toString(), "}"_s
        );
    }
};

struct AccessibilityText {
    RefPtr<StringImpl> text;
    AccessibilityTextSource textSource;

    AccessibilityText(RefPtr<StringImpl> text, AccessibilityTextSource source)
        : text(WTF::move(text))
        , textSource(source)
    { }
};

enum class AccessibilityTextOperationType {
    Select,
    Replace,
    Capitalize,
    Lowercase,
    Uppercase,
    ReplacePreserveCase
};

enum class AccessibilityTextOperationSmartReplace : bool { No, Yes };

struct AccessibilityTextOperation {
    Vector<SimpleRange> textRanges; // text on which perform the operation.
    AccessibilityTextOperationType type { AccessibilityTextOperationType::Select };
    Vector<RefPtr<StringImpl>> replacementStrings; // For type = Replace, ReplacePreserveCase.
    AccessibilityTextOperationSmartReplace smartReplace { AccessibilityTextOperationSmartReplace::Yes };
};

enum class AccessibilityOrientation : uint8_t {
    Undefined,
    Vertical,
    Horizontal
};

enum class DescendIntoContainers : bool { No, Yes };
enum class DidTimeout : bool { No, Yes };
enum class IncludeListMarkerText : bool { No, Yes };
enum class IncludeImageAltText : bool { No, Yes };
enum class TrimWhitespace : bool { No, Yes };

struct TextUnderElementMode {
    enum class Children : uint8_t {
        SkipIgnoredChildren,
        IncludeAllChildren,
        IncludeNameFromContentsChildren, // This corresponds to ARIA concept: nameFrom
    };

    Children childrenInclusion { Children::SkipIgnoredChildren };
    bool includeFocusableContent { false };
    bool considerHiddenState { true };
    bool inHiddenSubtree { false };
    IncludeListMarkerText includeListMarkers { IncludeListMarkerText::No };
    DescendIntoContainers descendIntoContainers { DescendIntoContainers::No };
    TrimWhitespace trimWhitespace { TrimWhitespace::Yes };
    CheckedPtr<Node> ignoredChildNode { nullptr };
    // Tracks nodes that have already been referenced via aria-labelledby during
    // the current name computation. These nodes should be skipped when encountered
    // directly in the tree to avoid double-counting.
    HashSet<const Node*>* nodesReferencedViaLabeledby { nullptr };

    bool isHidden() { return considerHiddenState && inHiddenSubtree; }
};

struct LineRange {
    unsigned startLineIndex;
    // This index is inclusive.
    unsigned endLineIndex;

    LineRange()
        : startLineIndex(0)
        , endLineIndex(0)
    { }
    explicit LineRange(unsigned startIndex, unsigned endIndex)
        : startLineIndex(startIndex)
        , endLineIndex(endIndex)
    { }

    RefPtr<StringImpl> debugDescription() const
    {
        return makeString("{start: "_s, startLineIndex, ", end: "_s, endLineIndex, '}');
    }
};

enum class AccessibilityVisiblePositionForBounds {
    First,
    Last,
};

enum class AccessibilityMathScriptObjectType { Subscript, Superscript };
enum class AccessibilityMathMultiscriptObjectType { PreSubscript, PreSuperscript, PostSubscript, PostSuperscript };

enum class CompositionState : uint8_t { Started, InProgress, Ended };

// Relationships between AX objects.
enum class AXRelation : uint8_t {
    None,
    Actions,
    ActionsOf,
    ActiveDescendant,
    ActiveDescendantOf,
    ControlledBy,
    ControllerFor,
    DescribedBy,
    DescriptionFor,
    Details,
    DetailsFor,
    ErrorMessage,
    ErrorMessageFor,
    FlowsFrom,
    FlowsTo,
    Headers,
    HeaderFor,
    LabeledBy,
    LabelFor,
    NativeLabeledBy,
    NativeLabelFor,
    OwnedBy,
    OwnerFor,
};
using AXRelations = HashMap<uint8_t, OrderedHashSet<AXID>>;

enum class SpinButtonType : bool {
    // The spin button is standalone. It has no separate controls, and should receive and perform actions itself.
    Standalone,
    // The spin button has separate increment and decrement controls.
    Composite
};

enum class ForceLayout : bool { No, Yes };

// Use this struct to store the isIgnored data that depends on the parents, so that in addChildren()
// we avoid going up the parent chain for each element while traversing the tree with useful information already.
struct AccessibilityIsIgnoredFromParentData {
    bool isValid : 1;
    bool isAXHidden : 1;
    bool isPresentationalChildOfAriaRole : 1;
    bool isDescendantOfBarrenParent : 1;

    AccessibilityIsIgnoredFromParentData(AXCoreObject* parent = nullptr)
        : isValid(!!parent)
        , isAXHidden(false)
        , isPresentationalChildOfAriaRole(false)
        , isDescendantOfBarrenParent(false)
    { }

    bool isNull() const { return !isValid; }
};

struct LineDecorationStyle {
    bool hasUnderline { false };
    Color underlineColor;
    bool hasLinethrough { false };
    Color linethroughColor;

    LineDecorationStyle() = default;
    explicit LineDecorationStyle(RenderObject& renderer);
    explicit LineDecorationStyle(bool hasUnderline, Color underlineColor, bool hasLinethrough, Color linethroughColor)
        : hasUnderline(hasUnderline)
        , underlineColor(underlineColor)
        , hasLinethrough(hasLinethrough)
        , linethroughColor(linethroughColor)
    { }
    bool operator==(const LineDecorationStyle&) const = default;

    RefPtr<StringImpl> debugDescription() const;
};

struct AttributedStringStyle {
#if PLATFORM(COCOA)
    RetainPtr<CTFontRef> font { nil };
#endif
    Color textColor;
    Color backgroundColor;
    bool isSubscript { false };
    bool isSuperscript { false };
    bool hasTextShadow { false };
    LineDecorationStyle lineStyle;

    bool operator==(const AttributedStringStyle&) const = default;

    bool hasUnderline() const { return lineStyle.hasUnderline; }
    Color underlineColor() const { return lineStyle.underlineColor; }
    bool hasLinethrough() const { return lineStyle.hasLinethrough; }
    Color linethroughColor() const { return lineStyle.linethroughColor; }
};

enum class AXDebugStringOption {
    Ignored,
    IsRemoteFrame,
    RelativeFrame,
    RemoteFrameOffset
};

enum class TextEmissionBehavior : uint8_t {
    None,
    Tab,
    Newline,
    DoubleNewline
};

enum class ListBoxInterpretation : uint8_t {
    ActuallyListBox,
    ActuallyStaticList,
    InvalidListBox,
    NotListBox
};

class AXCoreObject : public RefCountedAndCanMakeWeakPtr<AXCoreObject> {
public:
    virtual ~AXCoreObject() = default;
    RefPtr<StringImpl> debugDescription(bool verbose = false) const { return debugDescriptionInternal(verbose); }
    RefPtr<StringImpl> debugDescription(OptionSet<AXDebugStringOption> options) const { return debugDescriptionInternal(false, { options }); }

    inline AXID objectID() const { return m_id; }
    virtual std::optional<AXTreeID> treeID() const = 0;
    virtual ProcessID processID() const = 0;

    // When the corresponding WebCore object that this accessible object
    // represents is deleted, it must be detached.
    void detach(AccessibilityDetachmentType);
    virtual bool isDetached() const = 0;

    std::partial_ordering partialOrder(const AXCoreObject&);

    typedef Vector<Ref<AXCoreObject>> AccessibilityChildrenVector;

    virtual bool isAccessibilityObject() const = 0;
    virtual bool isAccessibilityNodeObject() const = 0;
    virtual bool isAccessibilityRenderObject() const = 0;
    virtual bool isAXIsolatedObjectInstance() const = 0;
    virtual bool isAXLocalFrame() const = 0;
    virtual bool isAXRemoteFrame() const = 0;

    bool isHeading() const { return role() == AccessibilityRole::Heading; }
    bool isLink() const { return role() == AccessibilityRole::Link; };
    bool isCode() const { return role() == AccessibilityRole::Code; }
    bool isImage() const { return role() == AccessibilityRole::Image; }
    bool isInImage() const;
    bool isImageMap() const { return role() == AccessibilityRole::ImageMap; }
    bool isVideo() const { return role() == AccessibilityRole::Video; }
    virtual bool isSecureField() const = 0;
    virtual bool isNativeTextControl() const = 0;
    bool isWebArea() const { return role() == AccessibilityRole::WebArea; }
    bool isRootWebArea() const;
    bool isCheckbox() const { return role() == AccessibilityRole::Checkbox; }
    bool isRadioButton() const { return role() == AccessibilityRole::RadioButton; }
    bool isListBox() const { return role() == AccessibilityRole::ListBox; }
    // For elements with role=listbox, checks its children to determine if it's actually a valid listbox, a static list, or neither.
    ListBoxInterpretation listBoxInterpretation() const;
    bool isListBoxOption() const { return role() == AccessibilityRole::ListBoxOption; }
    virtual bool isAttachment() const = 0;
    NODELETE bool isMenuRelated() const;
    bool isMenu() const { return role() == AccessibilityRole::Menu; }
    bool isMenuBar() const { return role() == AccessibilityRole::MenuBar; }
    NODELETE bool isMenuItem() const;
    bool isInputImage() const;
    bool isProgressIndicator() const { return role() == AccessibilityRole::ProgressIndicator || role() == AccessibilityRole::Meter; }
    bool isSlider() const { return role() == AccessibilityRole::Slider; }
    bool isControl() const;
    bool isRadioInput() const;
    // lists support (l, ul, ol, dl)
    NODELETE bool isList() const;
    virtual bool isDescriptionList() const = 0;
    bool isFileUploadButton() const;
    // True for a native select.
    bool isSelectElement() const { return elementName() == ElementName::HTML_select; }
    // Returns true for objects whose role implies interactivity. For example, when a screen
    // reader announces "link", it doesn't need to announce "clickable" or "pressable" — that
    // is implicit in the concept of a link.
    NODELETE bool isImplicitlyInteractive() const;
    bool isReplacedElement() const;

    virtual std::optional<InputType::Type> inputType() const = 0;

    // Table support.
    virtual bool isTable() const = 0;
    virtual bool isExposableTable() const = 0;
    unsigned tableLevel() const;
    NODELETE bool hasGridRole() const;
    NODELETE bool hasCellRole() const;
    NODELETE bool hasCellOrRowRole() const;
    bool supportsSelectedRows() const { return hasGridRole(); }
    virtual AccessibilityChildrenVector columns() = 0;
    virtual AccessibilityChildrenVector rows() = 0;
    virtual unsigned columnCount() = 0;
    virtual unsigned rowCount() = 0;
    // All the cells in the table.
    virtual AccessibilityChildrenVector cells() = 0;
    virtual AXCoreObject* cellForColumnAndRow(unsigned column, unsigned row) = 0;
    AccessibilityChildrenVector columnHeaders();
    virtual AccessibilityChildrenVector rowHeaders() = 0;
    virtual AccessibilityChildrenVector visibleRows() = 0;
    AccessibilityChildrenVector selectedCells();
    // Returns an object that contains, as children, all the objects that act as headers.
    virtual AXCoreObject* tableHeaderContainer() = 0;
    virtual int axColumnCount() const = 0;
    virtual int axRowCount() const = 0;

    // Table cell support.
    virtual bool isTableCell() const = 0;
    virtual RefPtr<AXCoreObject> parentTableIfTableCell() const = 0;
    virtual bool isExposedTableCell() const = 0;
    virtual bool isColumnHeader() const { return false; }
    virtual bool isRowHeader() const { return false; }
    bool isTableCellInSameRowGroup(AXCoreObject&);
    std::optional<AXID> rowGroupAncestorID() const;
    virtual RefPtr<StringImpl> cellScope() const { return { }; }
    // Returns the start location and row span of the cell.
    virtual std::pair<unsigned, unsigned> rowIndexRange() const = 0;
    // Returns the start location and column span of the cell.
    virtual std::pair<unsigned, unsigned> columnIndexRange() const = 0;
    virtual std::optional<unsigned> axColumnIndex() const = 0;
    virtual std::optional<unsigned> axRowIndex() const = 0;
    virtual RefPtr<StringImpl> axColumnIndexText() const = 0;
    virtual RefPtr<StringImpl> axRowIndexText() const = 0;

    // Table column support.
    bool isTableColumn() const { return role() == AccessibilityRole::Column; }
    virtual unsigned columnIndex() const = 0;
    AXCoreObject* columnHeader();

    // Table row support.
    virtual RefPtr<AXCoreObject> parentTable() const = 0;
    virtual bool isTableRow() const = 0;
    virtual RefPtr<AXCoreObject> parentTableIfExposedTableRow() const = 0;
    virtual bool isExposedTableRow() const = 0;
    virtual unsigned rowIndex() const = 0;
    RefPtr<AXCoreObject> rowHeader();

    // ARIA tree/grid row support.
    virtual bool isARIAGridRow() const = 0;
    virtual bool isARIATreeGridRow() const = 0;
    virtual AccessibilityChildrenVector disclosedRows() = 0; // Also implemented by ARIATreeItems.
    virtual RefPtr<AXCoreObject> disclosedByRow() const = 0;

    virtual bool isFieldset() const = 0;
    bool isImageMapLink() const;
    NODELETE bool isGroup() const;
#if PLATFORM(MAC)
    bool isEmptyGroup();
#endif

    // Native spin buttons.
    bool isSpinButton() const { return role() == AccessibilityRole::SpinButton; }
    SpinButtonType spinButtonType();
    virtual AXCoreObject* incrementButton() = 0;
    virtual AXCoreObject* decrementButton() = 0;

    virtual bool isMockObject() const = 0;
    bool isSwitch() const { return role() == AccessibilityRole::Switch; }
    bool isToggleButton() const { return role() == AccessibilityRole::ToggleButton; }
    NODELETE bool isTextControl() const;
    NODELETE static bool isTextControl(AccessibilityRole);
    virtual bool isEditableWebArea() const = 0;
    virtual bool isNonNativeTextControl() const = 0;
    bool isTabList() const { return role() == AccessibilityRole::TabList; }
    bool isTabItem() const { return role() == AccessibilityRole::Tab; }
    bool isRadioGroup() const { return role() == AccessibilityRole::RadioGroup; }
    bool isComboBox() const { return role() == AccessibilityRole::ComboBox; }
    bool isDateTime() const { return role() == AccessibilityRole::DateTime; }
    bool isGrid() const { return role() == AccessibilityRole::Grid; }
    bool isTree() const { return role() == AccessibilityRole::Tree; }
    bool isTreeGrid() const { return role() == AccessibilityRole::TreeGrid; }
    bool isTreeItem() const { return role() == AccessibilityRole::TreeItem; }
    bool isScrollbar() const { return role() == AccessibilityRole::ScrollBar; }
    bool isRemoteFrame() const { return role() == AccessibilityRole::RemoteFrame; }
    bool isLocalFrame() const { return role() == AccessibilityRole::LocalFrame; }
    bool isFrame() const;
#if PLATFORM(COCOA)
    virtual RetainPtr<id> remoteFramePlatformElement() const = 0;
    virtual pid_t remoteFramePID() const = 0;
    virtual std::optional<FrameIdentifier> remoteFrameID() const = 0;
#endif
    virtual bool hasRemoteFrameChild() const = 0;

    NODELETE bool isButton() const;
    bool isMeter() const { return role() == AccessibilityRole::Meter; }

    bool isListItem() const { return role() == AccessibilityRole::ListItem; }
    bool isCheckboxOrRadio() const { return isCheckbox() || isRadioButton(); }
    bool isScrollArea() const { return role() == AccessibilityRole::ScrollArea; }
    bool isCanvas() const { return role() == AccessibilityRole::Canvas; }
    bool isPopUpButton() const { return role() == AccessibilityRole::PopUpButton; }
    bool isColorWell() const { return role() == AccessibilityRole::ColorWell; }
    bool isSplitter() const { return role() == AccessibilityRole::Splitter; }
    bool isFocusableSplitter() const { return isSplitter() && canSetFocusAttribute(); }
    bool isToolbar() const { return role() == AccessibilityRole::Toolbar; }
    bool isSummary() const { return role() == AccessibilityRole::Summary; }
    bool isBlockquote() const { return role() == AccessibilityRole::Blockquote; }
#if ENABLE(MODEL_ELEMENT)
    bool isModel() const { return role() == AccessibilityRole::Model; }
#endif
    bool isLineBreak() const { return role() == AccessibilityRole::LineBreak; }

    NODELETE bool isLandmark() const;
    virtual bool isKeyboardFocusable() const = 0;
    virtual bool isOutput() const = 0;

    virtual bool isChecked() const = 0;
    virtual bool isEnabled() const = 0;
    virtual bool isSelected() const = 0;
    // The glyph of a selected option's visible ::checkmark (e.g. in a base-appearance select's picker), or the empty string.
    virtual RefPtr<StringImpl> selectedOptionCheckmark() const = 0;
    virtual bool isFocused() const = 0;
    virtual bool isIndeterminate() const = 0;
    virtual bool isLoaded() const = 0;
    virtual bool isMultiSelectable() const = 0;
    // FIXME: should need just one since onscreen should be !offscreen.
    virtual bool isOnScreen() const = 0;
    virtual bool isOffScreen() const = 0;
    virtual bool isPressed() const = 0;
    bool isUnvisitedLink() const { return isLink() && !isVisited(); }
    bool isVisitedLink() const { return isLink() && isVisited(); }
    virtual bool isVisited() const = 0;
    virtual bool isRequired() const = 0;
    bool supportsRequiredAttribute() const;
    virtual bool isExpanded() const = 0;
    virtual bool isVisible() const = 0;
    virtual bool isARIAHidden() const { return false; }
    bool isAXHidden() const;
    virtual void setIsExpanded(bool) = 0;
    virtual bool supportsCheckedState() const = 0;

    // In a multi-select list, many items can be selected but only one is active at a time.
    virtual bool isSelectedOptionActive() const = 0;

    virtual bool hasBoldFont() const = 0;
    virtual bool hasItalicFont() const = 0;

    // Returns all ranges of misspellings contained within the object.
    virtual Vector<AXTextMarkerRange> misspellingRanges() const = 0;
    virtual std::optional<SimpleRange> misspellingRange(const SimpleRange& start, AccessibilitySearchDirection) const = 0;
#if PLATFORM(COCOA)
    virtual std::optional<NSRange> visibleCharacterRange() const = 0;
#endif
    virtual bool hasPlainText() const = 0;
    virtual bool hasSameFont(AXCoreObject&) = 0;
    virtual bool hasSameFontColor(AXCoreObject&) = 0;
    virtual bool hasSameStyle(AXCoreObject&) = 0;
    bool isStaticText() const { return role() == AccessibilityRole::StaticText; }
    virtual bool hasUnderline() const = 0;
    bool hasHighlighting() const;
    virtual AXTextMarkerRange textInputMarkedTextMarkerRange() const = 0;

    virtual WallTime dateTimeValue() const = 0;
    virtual DateComponentsType dateTimeComponentsType() const = 0;
    bool supportsDatetimeAttribute() const;
    virtual RefPtr<StringImpl> datetimeAttributeValue() const = 0;

    virtual bool canSetFocusAttribute() const = 0;
    bool canSetTextRangeAttributes() const;
    virtual bool canSetValueAttribute() const = 0;
    bool canSetNumericValue() const { return role() == AccessibilityRole::ScrollBar; }
    virtual bool canSetSelectedAttribute() const = 0;
    bool canSetSelectedChildren() const;
    bool canSetExpandedAttribute() const;

    virtual Element* element() const = 0;
    NODELETE virtual Node* node() const = 0;
    virtual RenderObject* renderer() const = 0;

    virtual bool isIgnored() const = 0;
    // Returns std::nullopt if we don't have a cached ignored value.
    virtual std::optional<bool> cachedIsIgnored() const = 0;

    unsigned blockquoteLevel() const;
    unsigned headingLevel() const;
    virtual unsigned computedHeadingLevel() const { return 0; }
    virtual AccessibilityButtonState checkboxOrRadioValue() const = 0;
    virtual RefPtr<StringImpl> valueDescription() const = 0;
    virtual float valueForRange() const = 0;
    virtual float maxValueForRange() const = 0;
    virtual float minValueForRange() const = 0;
#if ENABLE(ATTACHMENT_ELEMENT)
    virtual bool hasProgress() const { return false; }
#endif
    AXCoreObject* selectedRadioButton();
    AXCoreObject* selectedTabItem();
    virtual int layoutCount() const = 0;
    virtual double loadingProgress() const = 0;
    virtual RefPtr<StringImpl> brailleLabel() const = 0;
    virtual RefPtr<StringImpl> brailleRoleDescription() const = 0;
    virtual RefPtr<StringImpl> embeddedImageDescription() const = 0;
    virtual std::optional<AccessibilityChildrenVector> imageOverlayElements() = 0;
    virtual FloatSize imageDataSize() const = 0;
    virtual RefPtr<SharedBuffer> imageData(const AXImageDataParameters&) const = 0;
    virtual RefPtr<StringImpl> extendedDescription() const = 0;

    NODELETE bool supportsActiveDescendant() const;
    bool isActiveDescendantOfFocusedContainer() const;
    virtual bool supportsARIAOwns() const = 0;
    NODELETE bool supportsARIARoleDescription() const;

    // Retrieval of related objects.
    RefPtr<AXCoreObject> activeDescendant() const;
    AccessibilityChildrenVector activeDescendantOfObjects() const { return relatedObjects(AXRelation::ActiveDescendantOf); }
    AccessibilityChildrenVector associatedActionElements() const { return relatedObjects(AXRelation::Actions); }
    AccessibilityChildrenVector ariaActionsOfObjects() const { return relatedObjects(AXRelation::ActionsOf); }
    AccessibilityChildrenVector controlledObjects() const { return relatedObjects(AXRelation::ControllerFor); }
    AccessibilityChildrenVector controllers() const { return relatedObjects(AXRelation::ControlledBy); }
    AccessibilityChildrenVector describedByObjects() const { return relatedObjects(AXRelation::DescribedBy); }
    AccessibilityChildrenVector descriptionForObjects() const { return relatedObjects(AXRelation::DescriptionFor); }
    AccessibilityChildrenVector detailedByObjects() const { return relatedObjects(AXRelation::Details); }
    AccessibilityChildrenVector detailsForObjects() const { return relatedObjects(AXRelation::DetailsFor); }
    AccessibilityChildrenVector errorMessageObjects() const { return relatedObjects(AXRelation::ErrorMessage); }
    AccessibilityChildrenVector errorMessageForObjects() const { return relatedObjects(AXRelation::ErrorMessageFor); }
    AccessibilityChildrenVector flowToObjects() const { return relatedObjects(AXRelation::FlowsTo); }
    AccessibilityChildrenVector flowFromObjects() const { return relatedObjects(AXRelation::FlowsFrom); }
    AccessibilityChildrenVector labeledByObjects() const { return relatedObjects(AXRelation::LabeledBy); }
    AccessibilityChildrenVector labelForObjects() const { return relatedObjects(AXRelation::LabelFor); }
    // This function exists because in the accname calculation, aria-labelledby takes precedence over "native"
    // labels (like <label for="z"><input id="z">), and thus we do not create a LabelFor relationship for the native
    // label. However, sometimes outside of accname, we do also want to know the native label relationship,
    // which is what this function is for.
    AccessibilityChildrenVector nativeLabeledByObjects() const { return relatedObjects(AXRelation::NativeLabeledBy); }
    AccessibilityChildrenVector ownedObjects() const { return relatedObjects(AXRelation::OwnerFor); }
    AccessibilityChildrenVector owners() const { return relatedObjects(AXRelation::OwnedBy); }
    virtual AccessibilityChildrenVector relatedObjects(AXRelation) const = 0;

    virtual AXCoreObject* internalLinkElement() const = 0;
    void appendRadioButtonGroupMembers(AccessibilityChildrenVector& linkedUIElements) const;
    void appendRadioButtonDescendants(AXCoreObject&, AccessibilityChildrenVector&) const;
    virtual AccessibilityChildrenVector radioButtonGroup() const = 0;

    virtual bool containsOnlyStaticText() const;
    bool isStaticTextLabel() const { return role() == AccessibilityRole::Label && containsOnlyStaticText(); }

    bool hasPopup() const { return popupValue() != AccessibilityPopupValue::False; }
    bool selfOrAncestorLinkHasPopup() const;
    virtual AccessibilityPopupValue popupValue() const = 0;
    RefPtr<StringImpl> popupValueString() const;
    virtual bool supportsHasPopup() const = 0;
    virtual bool pressedIsPresent() const = 0;
    // Assembled from aria-invalid, HTML constraint validation and any error message detected beside the
    // field. Prefer this over explicitInvalidStatus() for determining an object's computed / final invalid state.
    virtual RefPtr<StringImpl> invalidStatusIncludingInferred() const = 0;
    virtual bool supportsExpanded() const = 0;
    virtual bool supportsChecked() const = 0;
    virtual AccessibilitySortDirection sortDirection() const = 0;
    AccessibilitySortDirection sortDirectionIncludingAncestors() const;
    bool supportsRangeValue() const;
    virtual RefPtr<StringImpl> identifierAttribute() const = 0;
    virtual RefPtr<StringImpl> linkRelValue() const = 0;
    virtual Vector<RefPtr<StringImpl>> classList() const = 0;
    virtual AccessibilityCurrentState currentState() const = 0;
    virtual bool supportsCurrent() const = 0;
    RefPtr<StringImpl> currentValue() const;
    virtual bool supportsKeyShortcuts() const = 0;
    virtual RefPtr<StringImpl> keyShortcuts() const = 0;
#if PLATFORM(COCOA)
    // keyShortcuts(), with the modifier keys renamed to match the labels printed on Apple keyboards.
    RefPtr<StringImpl> keyShortcutsPlatformString() const;
#endif

    virtual bool isModalNode() const = 0;

    virtual bool supportsSetSize() const = 0;
    virtual bool supportsPosInSet() const = 0;
    virtual int setSize() const = 0;
    virtual int posInSet() const = 0;

    // ARIA drag and drop
    virtual bool supportsDropping() const = 0;
    virtual bool supportsDragging() const = 0;
    virtual bool isGrabbed() = 0;
    virtual void setARIAGrabbed(bool) = 0;
    virtual Vector<RefPtr<StringImpl>> determineDropEffects() const = 0;

    // Called on the root AX object to return the deepest available element.
    virtual RefPtr<AXCoreObject> accessibilityHitTest(const IntPoint&) const = 0;

    virtual RefPtr<AXCoreObject> focusedUIElement() const = 0;
    virtual RefPtr<AXCoreObject> focusedUIElementInAnyLocalFrame() const = 0;

#if PLATFORM(COCOA)
    virtual RetainPtr<RemoteAXObjectRef> remoteParent() const = 0;
#endif
    virtual AXCoreObject* parentObject() const = 0;
    virtual AXCoreObject* parentObjectUnignored() const;
    // The unignored parent for roles whose parent is structural rather than the nearest unignored
    // ancestor (currently a table row -> its exposed table); nullptr if no such special case applies.
    AXCoreObject* roleSpecificUnignoredParent() const;
    AXCoreObject* parentInCoreTree() const
    {
        // Returns the parent in the "core", platform-agnostic accessibility tree, which is not necessarily
        // the same parent that is actually exposed to assistive technologies (i.e. one that is unignored).
#if ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
        return parentObject();
#else
        return parentObjectUnignored();
#endif // ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
    }

#if ENABLE_ACCESSIBILITY_LOCAL_FRAME
    // When ENABLE_ACCESSIBILITY_LOCAL_FRAME is enabled, these return a parent or child
    // that crosses a local frame boundary. When the flag is off, all local frames are in the same AXObjectCache.
    virtual AXCoreObject* crossFrameParentObject() const = 0;
    virtual AXCoreObject* crossFrameChildObject() const = 0;
#endif

    // Helpers that run on any platform and return children and parents, calling the cross frame functions if needed
    // to walk between LocalFrames.
    AccessibilityChildrenVector crossFrameUnignoredChildren();
    size_t crossFrameUnignoredChildrenCount();
    // Whether this object hosts a cross-frame subtree that crossFrameUnignoredChildren() hoists.
    // Returns std::nullopt when the implementation can not cheaply determine (i.e. from a cache)
    // whether a cross-frame child is present.
    virtual std::optional<bool> cachedHasCrossFrameChild();
    AXCoreObject* crossFrameParentObjectUnignored() const;
    AccessibilityChildrenVector crossFrameChildrenIncludingIgnored(bool updateChildrenIfNeeded = true);
    bool crossFrameIsAncestorOfObject(const AXCoreObject&) const;
    bool crossFrameIsDescendantOfObject(const AXCoreObject&) const;
    // TODO: this name is not consistent with the others
    AXCoreObject* parentObjectIncludingCrossFrame() const;
    AXCoreObject* parentObjectUnignoredIncludingCrossFrame() const;

    // Finds the next or previous sibling that is not ignored. Uses the parent's
    // children() list, so it works for both live objects and isolated objects.
    RefPtr<AXCoreObject> nextSiblingUnignored() const;
    RefPtr<AXCoreObject> previousSiblingUnignored() const;

    // Finds objects within |this| object matching the given search criteria.
    virtual AccessibilityChildrenVector findMatchingObjectsWithin(AccessibilitySearchCriteria&&);
    virtual bool isDescendantOfRole(AccessibilityRole) const = 0;
    RefPtr<AXCoreObject> selfOrFirstTextDescendant();

    virtual bool isInDescriptionListTerm() const = 0;

    // Text selection
    virtual Vector<SimpleRange> findTextRanges(const AccessibilitySearchTextCriteria&) const = 0;
    virtual Vector<RefPtr<StringImpl>> performTextOperation(const AccessibilityTextOperation&) = 0;

    AccessibilityChildrenVector linkedObjects() const;
    virtual RefPtr<AXCoreObject> titleUIElement() const;
    virtual AXCoreObject* scrollBar(AccessibilityOrientation) = 0;

    virtual bool inheritsPresentationalRole() const = 0;

    using AXValue = Variant<bool, unsigned, float, RefPtr<StringImpl>, WallTime, AccessibilityButtonState, AXCoreObject*>;
    AXValue value();

    // Accessibility Text
    virtual void accessibilityText(Vector<AccessibilityText>&) const = 0;
    // A programmatic way to set a name on an AccessibleObject.
    virtual void setAccessibleName(AtomStringImpl*) = 0;

    bool fileUploadButtonReturnsValueInTitle() const
    {
#if PLATFORM(MAC)
        return true;
#else
        return false;
#endif
    }
    // This should be the visible text that's actually on the screen if possible.
    // If there's alternative text (e.g. provided by description()), that can override the title.
    // The `computedText` parameter is a performance optimization for callsites that have already computed the AccessibilityText.
    virtual RefPtr<StringImpl> title(Vector<AccessibilityText>* computedText = nullptr) const;
    // This is the value of the title HTML / SVG attribute, differing from the above function which refers to
    // the notion of "title" accessibility text, a composite of many different attributes and page text.
    virtual RefPtr<StringImpl> titleAttribute() const = 0;
    virtual RefPtr<StringImpl> webAreaTitle() const { return emptyString(); }

    virtual RefPtr<StringImpl> description() const = 0;

    virtual std::optional<RefPtr<StringImpl>> textContent() const = 0;
    virtual RefPtr<StringImpl> textContentPrefixFromListMarker() const = 0;
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
    virtual bool hasTextRuns() = 0;
    virtual TextEmissionBehavior textEmissionBehavior() const = 0;
    bool emitsNewline() const;
    // True when TextIterator considers this object's node to be a replaced element (form controls,
    // images, plugins, media, ...). The text-marker APIs represent these with a single U+FFFC
    // object replacement character (only when the object is unignored, see
    // AccessibilityObject::replacedNodeNeedsCharacter) rather than with newlines at their block
    // boundaries, because TextIterator handles them in handleReplacedElement, not exitNode.
    virtual bool isReplacedElementForTextEmission() const = 0;
    // True when this object's node is inside a user-agent shadow tree, e.g. the inner text of a
    // text field or the controls of a <video>. TextIterator walks the light DOM and so never emits
    // this text, and neither do the text-marker walks over document text.
    virtual bool isInUserAgentShadowTree() const = 0;
    // True when this object's node is in the shadow tree of an <input> or <textarea>, as opposed to
    // an ARIA text control.
    virtual bool isInsideNativeTextControl() const = 0;
    virtual RefPtr<StringImpl> listMarkerText() const = 0;
    virtual FontOrientation fontOrientation() const = 0;
#endif

    // Methods for determining accessibility text.
    virtual RefPtr<StringImpl> stringValue() const = 0;
    virtual RefPtr<StringImpl> textUnderElement(TextUnderElementMode = { }) const = 0;
    virtual RefPtr<StringImpl> text() const = 0;
    virtual unsigned textLength() const = 0;
    AccessibilityChildrenVector revealableContainers();
    // Text of objects within revealable containers (e.g. hidden="until-found" or collapsed details elements).
    // Returns empty string for text that is already revealed / visible.
    virtual RefPtr<StringImpl> revealableText() const = 0;
    // The word "container" is significant in this method name. This should only be true for elements / objects
    // that actually have the hidden-until-found markup, not descendants of hidden-until-found elements / objects.
    virtual bool isHiddenUntilFoundContainer() const = 0;
#if PLATFORM(COCOA)
    enum class SpellCheck : bool { No, Yes };
    virtual RetainPtr<NSAttributedString> attributedStringForTextMarkerRange(AXTextMarkerRange&&, SpellCheck) const = 0;
    virtual AttributedStringStyle stylesForAttributedString() const = 0;
    virtual Color textColor() const = 0;
    virtual RetainPtr<CTFontRef> font() const = 0;
#endif

#if PLATFORM(MAC)
    RetainPtr<NSMutableAttributedString> createAttributedString(StringView text, SpellCheck) const;
#endif

    virtual const RefPtr<StringImpl> placeholderValue() const = 0;

    // Abbreviations
    virtual RefPtr<StringImpl> abbreviation() const = 0;
    RefPtr<StringImpl> expandedTextValue() const;
    bool supportsExpandedTextValue() const;

    // Only if isColorWell()
    virtual SRGBA<uint8_t> colorValue() const = 0;

    AccessibilityRole role() const { return m_role; }
#if PLATFORM(MAC)
    // Non-localized string associated with the object role.
    RefPtr<StringImpl> rolePlatformString();
#else
    RefPtr<StringImpl> rolePlatformString() { return { }; }
#endif // PLATFORM(MAC)
    // Localized string that describes the object's role.
    RefPtr<StringImpl> roleDescription();
#if PLATFORM(MAC)
    RefPtr<StringImpl> rolePlatformDescription();
#else
    RefPtr<StringImpl> rolePlatformDescription() { return nullptr; }
#endif
    virtual RefPtr<StringImpl> ariaRoleDescription() const = 0;
    // Localized string that describes ARIA landmark roles.
    RefPtr<StringImpl> ariaLandmarkRoleDescription() const;
    // Non-localized string associated with the object's subrole.
    virtual RefPtr<StringImpl> subrolePlatformString() const = 0;

    bool supportsPressAction() const;
    virtual RefPtr<Element> actionElement() const = 0;

    // Rect relative to root document origin (i.e. absolute coordinates), disregarding viewport state.
    // This does not change when the viewport does (i.e via scrolling).
    virtual LayoutRect elementRect() const = 0;

    // Position relative to the viewport and normalized to screen coordinates.
    // Viewport-relative means that when the page scrolls, the portion of the page in the viewport changes, and thus
    // any viewport-relative rects do too (since they are either closer to or farther from the viewport origin after the scroll).
    virtual FloatPoint screenRelativePosition() const = 0;
    // This is the amount that the RemoteFrame is offset from its containing parent.
    virtual IntPoint remoteFrameOffset() const = 0;

#if ENABLE(ACCESSIBILITY_LOCAL_FRAME)
    virtual IntPoint frameScreenPosition() const = 0;
    virtual AffineTransform frameScreenTransform() const = 0;
    virtual bool isFrameGeometryInitialized() const { return true; }
#endif

    virtual FloatRect convertFrameToSpace(const FloatRect&, AccessibilityConversionSpace) const = 0;
#if PLATFORM(COCOA)
    virtual FloatRect convertRectToPlatformSpace(const FloatRect&, AccessibilityConversionSpace) const = 0;
#endif

    // Rect relative to the viewport.
    virtual FloatRect relativeFrame() const = 0;
#if PLATFORM(MAC)
    virtual FloatRect primaryScreenRect() const = 0;
#endif
    virtual IntSize size() const = 0;
    virtual IntPoint clickPoint() = 0;
    virtual Path elementPath() const = 0;
    virtual bool supportsPath() const;

    virtual CharacterRange selectedTextRange() const = 0;
    virtual int insertionPointLineNumber() const = 0;

#if ENABLE(WRITING_TOOLS)
    virtual bool writingToolsAvailable() const = 0;
#endif // ENABLE(WRITING_TOOLS)

    virtual URL url() const = 0;
    virtual VisibleSelection selection() const = 0;
    virtual RefPtr<StringImpl> selectedText() const = 0;
    virtual RefPtr<StringImpl> accessKey() const = 0;
    virtual RefPtr<StringImpl> localizedActionVerb() const = 0;
    virtual RefPtr<StringImpl> actionVerb() const = 0;

    // Widget support.
    virtual bool isWidget() const = 0;
    virtual Widget* widget() const = 0;
    virtual PlatformWidget platformWidget() const = 0;
    virtual Widget* widgetForAttachmentView() const = 0;
    virtual bool isPlugin() const = 0;

    // FIXME: Remove the following methods from the AXCoreObject interface and instead use methods such as axScrollView() if needed.
    virtual Page* page() const = 0;
    virtual Document* document() const = 0;
    virtual LocalFrameView* documentFrameView() const = 0;
    // Should eliminate the need for exposing scrollView().
    AXCoreObject* axScrollView() const;

    virtual RefPtr<StringImpl> language() const = 0;
    RefPtr<StringImpl> languageIncludingAncestors() const;
    virtual unsigned ariaLevel() const = 0;
    // True only when the author explicitly set role="group" on this object.
    virtual bool hasExplicitGroupRole() const = 0;
    // 1-based, to match the aria-level spec.
    unsigned hierarchicalLevel() const;
    virtual bool isInlineText() const = 0;

    virtual void setFocused(bool) = 0;
    virtual void setSelectedText(StringImpl*) = 0;
    virtual void setSelectedTextRange(CharacterRange&&) = 0;
    virtual bool setValue(StringImpl*) = 0;
    virtual void setValueIgnoringResult(StringImpl*) = 0;
    virtual bool replaceTextInRange(StringImpl*, const CharacterRange&) = 0;
    virtual bool insertText(StringImpl*) = 0;

    virtual bool setValue(float) = 0;
    virtual void setValueIgnoringResult(float) = 0;
    virtual void setSelected(bool) = 0;
    virtual void setSelectedRows(AccessibilityChildrenVector&&) = 0;

    virtual bool press() = 0;
    virtual bool syncPress() = 0;
    bool performDefaultAction() { return press(); }
    virtual bool performDismissAction() { return false; }
    virtual void performDismissActionIgnoringResult() = 0;

    // An object has an "explicit orientation" when its backing entity explicitly provides one,
    // vs. an "implicit" orientation which is determined inherently by its size or role.
    //
    // An example of an explicit orientation is one provided by aria-orientation. Another is scrollbars,
    // which inherently are horizontal or vertical.
    virtual std::optional<AccessibilityOrientation> explicitOrientation() const = 0;
    AccessibilityOrientation orientation() const;
    NODELETE std::optional<AccessibilityOrientation> defaultOrientation() const;

    virtual void increment() = 0;
    virtual void decrement() = 0;
    virtual void syncIncrement() = 0;
    virtual void syncDecrement() = 0;

    // When ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE) is true, this returns ignored children.
    // When it is not, it returns unignored children. After ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
    // is the default, we should rename this function to childrenIncludingIgnored, and all callers
    // should be audited to either use that, or unignoredChildren.
    virtual const AccessibilityChildrenVector& children(bool updateChildrenIfNeeded = true) LIFETIME_BOUND = 0;

    const AccessibilityChildrenVector& childrenIncludingIgnored(bool updateChildrenIfNeeded = true) LIFETIME_BOUND
    {
        return children(updateChildrenIfNeeded);
    };

    // Walks this object's descendants in pre-order through the core (include-ignored) AX tree,
    // calling `visitor` once per descendant. `visitor` returns an AXTraversalResult controlling
    // descent.
    //
    // Keeps a cached parent + siblings cursor so sibling walks and subtree ascents reuse one
    // parentObject() call per hop instead of re-fetching via nextSiblingIncludingIgnored() /
    // nextInPreOrder().
    template<typename Visitor>
    void traverseDescendantsIncludingIgnored(NOESCAPE const Visitor&, bool updateChildrenIfNeeded = true);

#if ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
    bool onlyAddsUnignoredChildren() const { return isTableColumn() || role() == AccessibilityRole::TableHeaderContainer; }
    virtual AccessibilityChildrenVector unignoredChildren(bool updateChildrenIfNeeded = true);
    bool hasUnignoredChild();
#else
    const AccessibilityChildrenVector& unignoredChildren(bool updateChildrenIfNeeded = true) LIFETIME_BOUND { return children(updateChildrenIfNeeded); }
    bool hasUnignoredChild()
    {
        const auto& children = this->children();
        return !children.isEmpty();
    }
#endif // ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
    virtual AccessibilityChildrenVector stitchedUnignoredChildren();
    virtual size_t stitchedUnignoredChildrenCount();
    virtual const AccessibilityChildrenVector* cachedUnignoredChildren() { return nullptr; }
    virtual const AccessibilityChildrenVector* cachedStitchedUnignoredChildren() { return nullptr; }
    virtual AccessibilityChildrenVector crossFrameUnignoredChildrenInRange(size_t start, size_t maxCount);

    virtual bool isBlockFlow() const { return false; }
    bool hasStitchableRole() const
    {
        return role() == AccessibilityRole::StaticText || role() == AccessibilityRole::ListMarker;
    }
    AXCoreObject* blockFlowAncestor() const;
    AXCoreObject* blockFlowAncestorForStitchable() const
    {
        return hasStitchableRole() ? blockFlowAncestor() : nullptr;
    }

    enum class IncludeGroupMembers : bool { No, Yes };
    virtual std::optional<AXStitchGroup> stitchGroup(IncludeGroupMembers = IncludeGroupMembers::Yes) const { return { }; }
    std::optional<AXStitchGroup> stitchGroupIfRepresentative() const;
    std::optional<AXID> stitchedIntoID() const
    {
        if (std::optional stitchGroup = this->stitchGroup(IncludeGroupMembers::No))
            return stitchGroup->representativeID();
        return std::nullopt;
    }

    // Resolves this object to its stitch-group representative when it has been stitched away
    // (i.e. removed from its parent's exposed children); otherwise returns this object. AT-facing
    // APIs that hand a single object to the client should route through this so a stitched-away
    // member is never exposed as an element that is absent from the tree.
    RefPtr<AXCoreObject> stitchRepresentativeOrSelf();

    // When ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE) is true, this returns IDs of ignored children.
    // When it is not, it returns IDs of unignored children. After ENABLE(INCLUDE_IGNORED_IN_CORE_AX_TREE)
    // is the default, we should rename this function to childrenIDsIncludingIgnored, as that is what all
    // callers will expect at the time this comment was written.
    Vector<AXID> childrenIDs(bool updateChildrenIfNeeded = true);
    RefPtr<AXCoreObject> nextInPreOrder(bool updateChildrenIfNeeded = true, AXCoreObject* stayWithin = nullptr);
    RefPtr<AXCoreObject> nextInPreOrder(bool updateChildrenIfNeeded, AXCoreObject* stayWithin, bool includeCrossFrame);
    AXCoreObject* nextSiblingIncludingIgnored(bool updateChildrenIfNeeded) const;
    AXCoreObject* nextSiblingIncludingIgnored(bool updateChildrenIfNeeded, bool includeCrossFrame) const;
    AXCoreObject* nextSiblingIncludingIgnoredOrParent() const;
    std::optional<AXID> idOfNextSiblingIncludingIgnoredOrParent() const
    {
        RefPtr object = nextSiblingIncludingIgnoredOrParent();
        return object ? std::optional(object->objectID()) : std::nullopt;
    }

    RefPtr<AXCoreObject> previousInPreOrder(bool updateChildrenIfNeeded = true, AXCoreObject* stayWithin = nullptr);
    RefPtr<AXCoreObject> previousInPreOrder(bool updateChildrenIfNeeded, AXCoreObject* stayWithin, bool includeCrossFrame);
    RefPtr<AXCoreObject> previousSiblingIncludingIgnored(bool updateChildrenIfNeeded);
    RefPtr<AXCoreObject> deepestLastChildIncludingIgnored(bool updateChildrenIfNeeded);

    void setIndexInParent(unsigned index)
    {
        m_indexInParent = index;
    }
    bool shouldSetChildIndexInParent() const
    {
        auto role = this->role();
        // Columns and table header containers add cells as children, but are not their "true" parent
        // (the rows are), so these two roles should not update their children's index-in-parent.
        return role != AccessibilityRole::Column && role != AccessibilityRole::TableHeaderContainer;
    }
    // Returns true if setting the index-in-parent was successful.
    bool setChildIndexInParent(AXCoreObject& child, unsigned index) const
    {
        bool shouldSetChildIndex = shouldSetChildIndexInParent();
        if (shouldSetChildIndex)
            child.setIndexInParent(index);
        return shouldSetChildIndex;
    }
    unsigned indexInParent() const { return m_indexInParent; }
#if ASSERT_ENABLED
    virtual void verifyChildrenIndexInParent() const = 0;
    void verifyChildrenIndexInParent(const AccessibilityChildrenVector&) const;
#endif

    virtual void detachFromParent() = 0;

    AccessibilityChildrenVector listboxSelectedChildren();
    AccessibilityChildrenVector selectedRows();
    AccessibilityChildrenVector selectedListItems();
    NODELETE bool canHaveSelectedChildren() const;
    AccessibilityChildrenVector selectedChildren();
    virtual void setSelectedChildren(const AccessibilityChildrenVector&) = 0;
    virtual AccessibilityChildrenVector visibleChildren() = 0;
    AccessibilityChildrenVector tabChildren();
    bool isDescendantOfObject(const AXCoreObject&) const;
    bool isAncestorOfObject(const AXCoreObject&) const;

    virtual RefPtr<StringImpl> nameAttribute() const = 0;

    virtual std::optional<SimpleRange> simpleRange() const = 0;
    virtual VisiblePositionRange visiblePositionRange() const = 0;
    virtual AXTextMarkerRange textMarkerRange() const = 0;

    virtual VisiblePositionRange visiblePositionRangeForLine(unsigned) const = 0;
    virtual VisiblePositionRange visiblePositionRangeForUnorderedPositions(const VisiblePosition&, const VisiblePosition&) const = 0;
    virtual VisiblePositionRange leftLineVisiblePositionRange(const VisiblePosition&) const = 0;
    virtual VisiblePositionRange rightLineVisiblePositionRange(const VisiblePosition&) const = 0;
    virtual VisiblePositionRange styleRangeForPosition(const VisiblePosition&) const = 0;
    virtual VisiblePositionRange lineRangeForPosition(const VisiblePosition&) const = 0;

    virtual std::optional<SimpleRange> rangeForCharacterRange(const CharacterRange&) const = 0;
#if PLATFORM(COCOA)
    virtual AXTextMarkerRange textMarkerRangeForNSRange(const NSRange&) const = 0;
#endif
#if PLATFORM(MAC)
    virtual AXTextMarkerRange selectedTextMarkerRange() const = 0;

    // Character offset of `marker` within this object's textMarkerRange,
    // 0..numberOfCharacters. Returns std::nullopt when `marker` does not lie
    // within this object's range, or when the range cannot be determined.
    // The returned value is the natural counterpart to AXIndexForTextMarker
    // (which is document-root-relative); this is receiver-relative.
    std::optional<unsigned> relativeIndexForTextMarker(const AXTextMarker&);
#endif

    virtual IntRect boundsForRange(const SimpleRange&) const = 0;
    virtual void setSelectedVisiblePositionRange(const VisiblePositionRange&) const = 0;

    virtual VisiblePosition visiblePositionForPoint(const IntPoint&) const = 0;
    virtual VisiblePosition visiblePositionForIndex(unsigned, bool /* lastIndexOK */) const = 0;
    virtual VisiblePosition nextLineEndPosition(const VisiblePosition&) const = 0;
    virtual VisiblePosition previousLineStartPosition(const VisiblePosition&) const = 0;

    virtual VisiblePosition visiblePositionForIndex(int) const = 0;
    virtual int indexForVisiblePosition(const VisiblePosition&) const = 0;

    virtual int lineForPosition(const VisiblePosition&) const = 0;

    virtual CharacterRange doAXRangeForLine(unsigned) const = 0;
    virtual CharacterRange characterRangeForPoint(const IntPoint&) const = 0;
    virtual CharacterRange doAXRangeForIndex(unsigned) const = 0;
    virtual CharacterRange doAXStyleRangeForIndex(unsigned) const = 0;

    virtual RefPtr<StringImpl> doAXStringForRange(const CharacterRange&) const = 0;
    virtual IntRect doAXBoundsForRange(const CharacterRange&) const = 0;
    virtual IntRect doAXBoundsForRangeUsingCharacterOffset(const CharacterRange&) const = 0;

    virtual unsigned doAXLineForIndex(unsigned) = 0;

    virtual RefPtr<StringImpl> computedRoleString() const = 0;

    virtual bool isValueAutofillAvailable() const = 0;
    virtual AutoFillButtonType valueAutofillButtonType() const = 0;

    // Used by an ARIA tree to get all its rows.
    // FIXME: this should be folded into rows().
    AccessibilityChildrenVector ariaTreeRows();
    // Used by an ARIA tree item to get only its content, and not its child tree items and groups.
    AccessibilityChildrenVector ariaTreeItemContent();

    // ARIA live-region features.
    static bool liveRegionStatusIsEnabled(AtomStringImpl*);
    static const RefPtr<StringImpl> defaultLiveRegionStatusForRole(AccessibilityRole);
    bool supportsLiveRegion(bool excludeIfOff = true) const;
#if PLATFORM(MAC)
    virtual AccessibilityChildrenVector allSortedLiveRegions() const = 0;
    virtual AccessibilityChildrenVector allSortedNonRootWebAreas() const = 0;
    AccessibilityChildrenVector crossFrameSortedDescendants(size_t limit, PreSortedObjectType) const;
#endif // PLATFORM(MAC)
    AXCoreObject* liveRegionAncestor(bool excludeIfOff = true) const;
    virtual const RefPtr<StringImpl> explicitLiveRegionStatus() const = 0;
    const RefPtr<StringImpl> liveRegionStatus() const;
    virtual const RefPtr<StringImpl> explicitLiveRegionRelevant() const = 0;
    const RefPtr<StringImpl> liveRegionRelevant() const;
    virtual bool liveRegionAtomic() const = 0;
    virtual bool isBusy() const = 0;
    virtual RefPtr<StringImpl> explicitAutoCompleteValue() const = 0;
    RefPtr<StringImpl> autoCompleteValue() const;

    // Make this object visible by scrolling as many nested scrollable views as needed.
    virtual void scrollToMakeVisible() const = 0;
    // Same, but if the whole object can't be made visible, try for this subrect, in local coordinates.
    virtual void scrollToMakeVisibleWithSubFocus(IntRect&&) const = 0;
    // Scroll this object to a given point in global coordinates of the top-level window.
    virtual void scrollToGlobalPoint(IntPoint&&) const = 0;

    AccessibilityChildrenVector contents();

    // All math elements return true for isMathElement().
    virtual bool isMathElement() const = 0;
    virtual bool isMathFraction() const = 0;
    virtual bool isMathFenced() const = 0;
    virtual bool isMathSubscriptSuperscript() const = 0;
    virtual bool isMathRow() const = 0;
    virtual bool isMathUnderOver() const = 0;
    virtual bool isMathRoot() const = 0;
    virtual bool isMathSquareRoot() const = 0;
    virtual bool isMathTable() const = 0;
    virtual bool isMathTableRow() const = 0;
    virtual bool isMathTableCell() const = 0;
    virtual bool isMathMultiscript() const = 0;
    virtual bool isMathToken() const = 0;
    virtual bool isAnonymousMathOperator() const = 0;

    // Root components.
    virtual std::optional<AccessibilityChildrenVector> mathRadicand() = 0;
    virtual RefPtr<AXCoreObject> mathRootIndexObject() = 0;

    // Under over components.
    virtual RefPtr<AXCoreObject> mathUnderObject() = 0;
    virtual RefPtr<AXCoreObject> mathOverObject() = 0;

    // Fraction components.
    virtual RefPtr<AXCoreObject> mathNumeratorObject() = 0;
    virtual RefPtr<AXCoreObject> mathDenominatorObject() = 0;

    // Subscript/superscript components.
    virtual RefPtr<AXCoreObject> mathBaseObject() = 0;
    virtual RefPtr<AXCoreObject> mathSubscriptObject() = 0;
    virtual RefPtr<AXCoreObject> mathSuperscriptObject() = 0;

    // Fenced components.
    virtual RefPtr<StringImpl> mathFencedOpenString() const = 0;
    virtual RefPtr<StringImpl> mathFencedCloseString() const = 0;
    virtual int mathLineThickness() const = 0;

    // Multiscripts components.
    typedef std::pair<AXCoreObject*, AXCoreObject*> AccessibilityMathMultiscriptPair;
    typedef Vector<AccessibilityMathMultiscriptPair> AccessibilityMathMultiscriptPairs;
    virtual void mathPrescripts(AccessibilityMathMultiscriptPairs&) = 0;
    virtual void mathPostscripts(AccessibilityMathMultiscriptPairs&) = 0;

    AccessibilityObjectWrapper* wrapper() const LIFETIME_BOUND { return m_wrapper.get(); }
#if PLATFORM(COCOA)
    WEBCORE_EXPORT RetainPtr<id> platformElement() const;
#endif
    void setWrapper(AccessibilityObjectWrapper* wrapper) { m_wrapper = wrapper; }
    void setWrapperFrom(const AXCoreObject& other) { m_wrapper = other.m_wrapper; }
    void detachWrapper(AccessibilityDetachmentType);

#if PLATFORM(IOS_FAMILY)
    virtual unsigned accessibilitySecureFieldLength() = 0;
    virtual bool hasTouchEventListener() const = 0;
#endif

    // allows for an AccessibilityObject to update its render tree or perform
    // other operations update type operations
    virtual void updateBackingStore() = 0;

#if PLATFORM(COCOA)
    virtual bool preventKeyboardDOMEventDispatch() const = 0;
    virtual void setPreventKeyboardDOMEventDispatch(bool) = 0;
    virtual Style::SpeakAs speakAs() const = 0;
    RefPtr<StringImpl> speechHint() const;

    // The `computedText` parameter is a performance optimization for callsites that have already computed the AccessibilityText.
    RefPtr<StringImpl> descriptionAttributeValue(Vector<AccessibilityText>* computedText = nullptr) const;
    RefPtr<StringImpl> helpTextAttributeValue() const;

    virtual bool hasApplePDFAnnotationAttribute() const = 0;
#endif

#if PLATFORM(MAC)
    virtual bool caretBrowsingEnabled() const = 0;
    virtual void setCaretBrowsingEnabled(bool) = 0;
#endif

    virtual bool hasClickHandler() const = 0;
    virtual bool hasCursorPointer() const = 0;
    virtual bool showsCursorOnHover() const = 0;
    // Returns true if the node associated with this object has a computed
    // style of pointer-events:none.
    virtual bool hasPointerEventsNone() const = 0;
    AXCoreObject* clickableSelfOrNonInteractiveAncestor();
    RefPtr<AXCoreObject> clickableSelfOrAncestor(ClickHandlerFilter = ClickHandlerFilter::ExcludeBody) const;
    AXCoreObject* focusableAncestor() const;
    AXCoreObject* editableAncestor() const;
    RefPtr<AXCoreObject> highestEditableAncestor() const;
    AXCoreObject* exposedTableAncestor(bool includeSelf = false) const;
    AXCoreObject* detailsAncestor() const;

    virtual AccessibilityChildrenVector documentLinks() = 0;

    virtual bool hasElementName(ElementName tag) const = 0;
    virtual ElementName elementName() const = 0;

    virtual bool hasAttachmentTag() const = 0;
    virtual bool hasBodyTag() const = 0;
    virtual bool hasMarkTag() const = 0;
    virtual bool hasRowGroupTag() const = 0;

    virtual RefPtr<StringImpl> innerHTML() const = 0;
    virtual RefPtr<StringImpl> outerHTML() const = 0;

#if ENABLE(MODEL_ELEMENT_ACCESSIBILITY)
    virtual ModelPlayerAccessibilityChildren modelElementChildren() = 0;
#endif

    RefPtr<StringImpl> infoStringForTesting();

protected:
    AXCoreObject() = delete;
    explicit AXCoreObject(AXID axID)
        : m_id(axID)
    { }

    explicit AXCoreObject(AXID axID, AccessibilityRole role)
        : m_role(role)
        , m_id(axID)
    { }

    explicit AXCoreObject(AXID axID, AccessibilityRole role, bool getsGeometryFromChildren)
        : m_role(role)
        , m_getsGeometryFromChildren(getsGeometryFromChildren)
        , m_id(axID)
    { }

    std::optional<AXStitchGroup> stitchGroupFromGroups(const Vector<AXStitchGroup>*, IncludeGroupMembers) const;

private:
    virtual RefPtr<StringImpl> debugDescriptionInternal(bool, std::optional<OptionSet<AXDebugStringOption>> = std::nullopt) const = 0;

    // Detaches this object from the objects it references and it is referenced by.
    virtual void detachRemoteParts(AccessibilityDetachmentType) = 0;
    virtual void detachPlatformWrapper(AccessibilityDetachmentType) = 0;

    void ariaTreeRows(AXCoreObject::AccessibilityChildrenVector& rows, AXCoreObject::AccessibilityChildrenVector& ancestors);

    size_t indexInSiblings(const AccessibilityChildrenVector&) const;

// MARK: Member variables
protected:
    AccessibilityRole m_role { AccessibilityRole::Unknown };
    // Only used by AccessibilityObject, but placed here to use space that would otherwise be taken by padding.
    OptionSet<AXAncestorFlag> m_ancestorFlags;
    // Only used by AccessibilityObject, but placed here to use space that would otherwise be taken by padding.
    AccessibilityObjectInclusion m_lastKnownIsIgnoredValue { AccessibilityObjectInclusion::DefaultBehavior };
    // Only used by AccessibilityObject, but placed here to use space that would otherwise be taken by padding.
    // FIXME: This can be replaced by AXAncestorFlags.
    AccessibilityIsIgnoredFromParentData m_isIgnoredFromParentData;

    // This index always refers to the parent's m_children. Keep in mind that when
    // ENABLE(INCLUDE_IGNORE_IN_CORE_AX_TREE), m_children includes ignored objects, so cannot be
    // used to determine the place of |this| relative to its unignored siblings (only its ignored ones).
    unsigned m_indexInParent;

    bool m_childrenDirty { false };
    // Only used by AccessibilityObject, but placed here to use space that would otherwise be taken by padding.
    bool m_subtreeDirty { false };
    // Only used by AccessibilityObject, but placed here to use space that would otherwise be taken by padding.
    mutable bool m_childrenInitialized { false };
    // Only used by AXIsolatedObject, but placed here to use space that would otherwise be taken by padding.
    // Some objects (e.g. display:contents) form their geometry through their children.
    bool m_getsGeometryFromChildren { false };

private:
    AXID m_id;
#if PLATFORM(COCOA)
    RetainPtr<WebAccessibilityObjectWrapper> m_wrapper;
#elif PLATFORM(WIN)
    COMPtr<AccessibilityObjectWrapper> m_wrapper;
#elif PLATFORM(PLAYSTATION) || PLATFORM(HAIKU)
    RefPtr<AccessibilityObjectWrapper> m_wrapper;
#elif USE(ATSPI)
    RefPtr<AccessibilityObjectAtspi> m_wrapper;
#endif
};

inline Vector<AXID> axIDs(const AXCoreObject::AccessibilityChildrenVector& objects)
{
    return WTF::map(objects, [](auto& object) {
        return object->objectID();
    });
}

template<typename Visitor>
void AXCoreObject::traverseDescendantsIncludingIgnored(NOESCAPE const Visitor& visitor, bool updateChildrenIfNeeded)
{
    if (childrenIncludingIgnored(updateChildrenIfNeeded).isEmpty())
        return;

    // Ascend via this stack, not parentObject(), which can disagree with a stale children list and cycle forever.
    struct Ancestor {
        Ref<AXCoreObject> object;
        size_t nextChildIndex { 0 };
    };
    Vector<Ancestor, 16> ancestors;
    ancestors.append({ *this });

    while (!ancestors.isEmpty()) {
        auto& ancestor = ancestors.last();
        Ref ancestorObject = ancestor.object;
        const auto& siblings = ancestorObject->childrenIncludingIgnored(/* updateChildrenIfNeeded */ false);
        if (ancestor.nextChildIndex >= siblings.size()) {
            ancestors.removeLast();
            continue;
        }

        Ref descendant = siblings[ancestor.nextChildIndex++];
        AXTraversalResult result = visitor(descendant.get());
        if (result == AXTraversalResult::Stop)
            return;

        // Columns and TableHeaderContainers add cells despite not being their "true" parent (the rows are).
        if (result != AXTraversalResult::Descend || !descendant->shouldSetChildIndexInParent())
            continue;

        bool isAncestor = ancestors.containsIf([&](const auto& entry) {
            return entry.object.ptr() == descendant.ptr();
        });
        if (!isAncestor && !descendant->childrenIncludingIgnored(updateChildrenIfNeeded).isEmpty())
            ancestors.append({ WTF::move(descendant) });
    }
}

#if PLATFORM(MAC)
void attributedStringSetExpandedText(NSMutableAttributedString *, const AXCoreObject&, const NSRange&);
void attributedStringSetNeedsSpellCheck(NSMutableAttributedString *, const AXCoreObject&);
void attributedStringSetElement(NSMutableAttributedString *, NSString *attribute, const AXCoreObject&, const NSRange&);
#endif // PLATFORM(MAC)

inline const RefPtr<StringImpl> AXCoreObject::defaultLiveRegionStatusForRole(AccessibilityRole role)
{
    switch (role) {
    case AccessibilityRole::ApplicationAlertDialog:
    case AccessibilityRole::ApplicationAlert:
        return "assertive"_si;
    case AccessibilityRole::ApplicationLog:
    case AccessibilityRole::ApplicationStatus:
        return "polite"_si;
    case AccessibilityRole::ApplicationTimer:
    case AccessibilityRole::ApplicationMarquee:
        return "off"_si;
    default:
        return nullAtom();
    }
}

inline bool AXCoreObject::liveRegionStatusIsEnabled(AtomStringImpl* liveRegionStatus)
{
    return equalLettersIgnoringASCIICase(liveRegionStatus, "polite"_s) || equalLettersIgnoringASCIICase(liveRegionStatus, "assertive"_s);
}

inline const RefPtr<StringImpl> AXCoreObject::liveRegionRelevant() const
{
    auto explicitValue = explicitLiveRegionRelevant();
    // Default aria-relevant = "additions text".
    return isEmpty(explicitValue) ? "additions text"_si : explicitValue;
}

inline const RefPtr<StringImpl> AXCoreObject::liveRegionStatus() const
{
    auto explicitStatus = explicitLiveRegionStatus();
    return isEmpty(explicitStatus) ? defaultLiveRegionStatusForRole(role()) : explicitStatus;
}

inline bool AXCoreObject::supportsLiveRegion(bool excludeIfOff) const
{
    auto liveRegionStatusValue = liveRegionStatus();
    return excludeIfOff ? liveRegionStatusIsEnabled(AtomStringImpl::add(liveRegionStatusValue).get()) : !isEmpty(liveRegionStatusValue);
}

inline SpinButtonType AXCoreObject::spinButtonType()
{
    ASSERT_WITH_MESSAGE(isSpinButton(), "spinButtonType() should only be called on spinbuttons.");
    return incrementButton() || decrementButton() ? SpinButtonType::Composite : SpinButtonType::Standalone;
}

inline bool AXCoreObject::canSetTextRangeAttributes() const
{
    return isTextControl();
}

inline bool AXCoreObject::canSetExpandedAttribute() const
{
    return supportsExpanded();
}

inline bool AXCoreObject::canSetSelectedChildren() const
{
    return isListBox() && isEnabled();
}

inline void AXCoreObject::detach(AccessibilityDetachmentType detachmentType)
{
    detachWrapper(detachmentType);
    if (detachmentType != AccessibilityDetachmentType::ElementChanged)
        detachRemoteParts(detachmentType);
}

inline void AXCoreObject::detachWrapper(AccessibilityDetachmentType detachmentType)
{
    detachPlatformWrapper(detachmentType);
    m_wrapper = nullptr;
}

inline Vector<AXID> AXCoreObject::childrenIDs(bool updateChildrenIfNeeded)
{
    return axIDs(children(updateChildrenIfNeeded));
}

inline bool AXCoreObject::isFrame() const
{
    auto role = this->role();
    return role == AccessibilityRole::LocalFrame || role == AccessibilityRole::RemoteFrame;
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
inline bool AXCoreObject::emitsNewline() const
{
    auto behavior = textEmissionBehavior();
    return behavior == TextEmissionBehavior::Newline || behavior == TextEmissionBehavior::DoubleNewline;
}
#endif // ENABLE(ACCESSIBILITY_ISOLATED_TREE)

namespace Accessibility {

constexpr unsigned maxDescendantTraversalIterations = 100000;

template<typename T, typename MatchFunctionT, typename StopFunctionT>
T* crossFrameFindAncestor(const T& object, bool includeSelf, NOESCAPE const MatchFunctionT& matches, NOESCAPE const StopFunctionT& shouldStop)
{
    if (includeSelf) {
        if (shouldStop(const_cast<T&>(object)))
            return nullptr;
        if (matches(const_cast<T&>(object)))
            return const_cast<T*>(&object);
    }

    // Keep both the current ancestor and its child alive while running the callbacks, then
    // return the match by fetching it again from its child.
    RefPtr<const T> child = &object;
    for (RefPtr<T> current = object.parentObjectIncludingCrossFrame(); current; current = current->parentObjectIncludingCrossFrame()) {
        if (shouldStop(*current))
            return nullptr;

        if (matches(*current))
            return child->parentObjectIncludingCrossFrame();

        child = current;
    }
    return nullptr;
}

template<typename T, typename MatchFunctionT, typename StopFunctionT>
T* findAncestor(const T& object, bool includeSelf, NOESCAPE const MatchFunctionT& matches, NOESCAPE const StopFunctionT& shouldStop)
{
    if (includeSelf) {
        if (shouldStop(const_cast<T&>(object)))
            return nullptr;
        if (matches(const_cast<T&>(object)))
            return const_cast<T*>(&object);
    }

    // Keep both the current ancestor and its child alive while running the callbacks, then
    // return the match by fetching it again from its child.
    RefPtr<const T> child = &object;
    for (RefPtr<T> current = object.parentObject(); current; current = current->parentObject()) {
        if (shouldStop(*current))
            return nullptr;

        if (matches(*current))
            return child->parentObject();

        child = current;
    }
    return nullptr;
}

template<typename T, typename MatchFunctionT>
T* findAncestor(const T& object, bool includeSelf, NOESCAPE const MatchFunctionT& matches)
{
    return findAncestor(object, includeSelf, matches, [] (const auto&) {
        return false;
    });
}

template<typename T, typename MatchFunctionT>
T* crossFrameFindAncestor(const T& object, bool includeSelf, NOESCAPE const MatchFunctionT& matches)
{
    return crossFrameFindAncestor(object, includeSelf, matches, [] (const auto&) {
        return false;
    });
}

template<typename T, typename F>
RefPtr<T> clickableSelfOrAncestor(const T& startObject, NOESCAPE const F& shouldStop)
{
    RefPtr<T> ancestor = findAncestor<T>(startObject, true, [](const auto& ancestor) {
        return ancestor.hasClickHandler();
    }, shouldStop);

    // Presentational objects should not be allowed to be clicked.
    if (ancestor && ancestor->role() == AccessibilityRole::Presentational)
        return nullptr;
    return ancestor;
}

template<typename T>
RefPtr<T> findRelatedObjectInAncestry(const T& object, AXRelation relation, const T& descendant)
{
    auto relatedObjects = object.relatedObjects(relation);
    for (const auto& relatedObject : relatedObjects) {
        RefPtr ancestor = findAncestor(descendant, false, [&relatedObject](const auto& ancestor) {
            return relatedObject.get() == &ancestor;
        });
        if (ancestor)
            return ancestor;
    }
    return nullptr;
}

template<typename T, typename F>
RefPtr<AXCoreObject> findUnignoredDescendant(T& object, bool includeSelf, NOESCAPE const F& matches)
{
    if (includeSelf && matches(object) && !object.isIgnored())
        return &object;

    Vector<Ref<AXCoreObject>> stack;
    for (const auto& child : object.childrenIncludingIgnored())
        stack.append(child);

    unsigned iterationCount = 0;
#if AX_ASSERTS_ENABLED
    HashSet<Ref<AXCoreObject>> visited;
#endif

    RefPtr<AXCoreObject> result = nullptr;
    while (!stack.isEmpty()) {
        if (++iterationCount > maxDescendantTraversalIterations)
            break;

        Ref current = stack.takeLast();
#if AX_ASSERTS_ENABLED
        bool foundCycle = !visited.add(current.copyRef()).isNewEntry;
        AX_ASSERT(!foundCycle);
        if (foundCycle)
            break;
#endif
        if (matches(current.get()) && !current->isIgnored()) {
            result = current.ptr();
            break;
        }

        for (const auto& child : current->childrenIncludingIgnored())
            stack.append(child);
    }
    return result;
}

template<typename T, typename F>
RefPtr<T> findUnignoredChild(T& object, NOESCAPE const F& matches)
{
    for (auto& child : object.unignoredChildren()) {
        if (matches(child))
            return downcast<T>(child.ptr());
    }
    return nullptr;
}

template<typename T, typename F>
void enumerateAncestors(const T& object, bool includeSelf, NOESCAPE const F& lambda)
{
    if (includeSelf)
        lambda(object);

    if (auto* parent = object.parentObject())
        enumerateAncestors(*parent, true, lambda);
}

template<typename T, typename F>
void enumerateDescendantsIncludingIgnored(T& object, bool includeSelf, NOESCAPE const F& lambda)
{
    if (includeSelf)
        lambda(object);

    unsigned iterationCount = 0;
#if AX_ASSERTS_ENABLED
    HashSet<Ref<AXCoreObject>> visited;
#endif

    Vector<Ref<AXCoreObject>> stack;
    for (auto& child : object.childrenIncludingIgnored())
        stack.append(child);

    while (!stack.isEmpty()) {
        if (++iterationCount > maxDescendantTraversalIterations)
            break;

        Ref current = stack.takeLast();
#if AX_ASSERTS_ENABLED
        bool foundCycle = !visited.add(current.copyRef()).isNewEntry;
        AX_ASSERT(!foundCycle);
        if (foundCycle)
            break;
#endif
        lambda(current.get());
        for (auto& child : current->childrenIncludingIgnored())
            stack.append(child);
    }
}

template<typename T, typename F>
void enumerateUnignoredDescendants(T& object, bool includeSelf, NOESCAPE const F& lambda)
{
    if (includeSelf)
        lambda(object);

    // Children go onto the stack last to first, so that they come off it in document order.
    Vector<Ref<AXCoreObject>> stack;
    const auto& children = object.unignoredChildren();
    for (const auto& child : children | std::views::reverse)
        stack.append(child);

    unsigned iterationCount = 0;
#if AX_ASSERTS_ENABLED
    HashSet<Ref<AXCoreObject>> visited;
#endif

    while (!stack.isEmpty()) {
        if (++iterationCount > maxDescendantTraversalIterations)
            break;

        Ref current = stack.takeLast();
#if AX_ASSERTS_ENABLED
        bool foundCycle = !visited.add(current.copyRef()).isNewEntry;
        AX_ASSERT(!foundCycle);
        if (foundCycle)
            break;
#endif
        lambda(current.get());
        const auto& currentChildren = current->unignoredChildren();
        for (const auto& child : currentChildren | std::views::reverse)
            stack.append(child);
    }
}

template<typename U> inline void performFunctionOnMainThreadAndWait(U&& lambda)
{
    callOnMainThreadAndWait([lambda = std::forward<U>(lambda)] () {
        lambda();
    });
}

template<typename U> inline void performFunctionOnMainThread(U&& lambda)
{
    ensureOnMainThread([lambda = std::forward<U>(lambda)] () mutable {
        lambda();
    });
}

template<typename T = std::monostate>
struct TimeoutSafeSemaphore : ThreadSafeRefCounted<TimeoutSafeSemaphore<T>> {
    // This struct is useful for passing in lambdas from one thread to another, as it is ref-counted,
    // meaning it won't be destroyed out from any thread involved even when a timeout happens
    // and one of the threads moves on (which would normally destroy the semaphore it had on
    // the stack, causing a use-after-free).

    BinarySemaphore semaphore;
    std::atomic<bool> shouldSignal { true };
    std::optional<T> value { std::nullopt };

    void signal() { semaphore.signal(); }
    bool wait(Seconds timeout) { return semaphore.waitFor(timeout); }
};

constexpr Seconds HitTestCacheExpiration = 500_ms;
// Timeout constants for retrieveValueFromMainThreadWithTimeoutAndDefault.
// These are grouped by operation type to make it easier to tune timeouts.
constexpr Seconds HitTestTimeout = 15_ms;
constexpr Seconds BoundingBoxTimeout = 25_ms;
constexpr Seconds GeneralPropertyTimeout = 25_ms;
constexpr Seconds VisibilityCheckTimeout = 50_ms;
constexpr Seconds SpellCheckTimeout = 100_ms;
constexpr Seconds LineRectsAndTextTimeout = 100_ms;
constexpr Seconds TextMarkerForBoundsTimeout = 100_ms;
constexpr Seconds InteractiveTimeout = 250_ms;
constexpr Seconds ImageDataTimeout = 250_ms;
constexpr Seconds PluginTimeout = 500_ms;

template<typename U>
inline DidTimeout performFunctionOnMainThreadAndWaitWithTimeout(U&& lambda, Seconds timeout)
{
    if (isMainThread()) {
        std::forward<U>(lambda)();
        return DidTimeout::No;
    }

    Ref<TimeoutSafeSemaphore<>> semaphore = adoptRef(*new TimeoutSafeSemaphore<>);
    ensureOnMainThread([semaphore, lambda = std::forward<U>(lambda)] () mutable {
        lambda();
        // Only signal if the calling thread didn't timeout waiting for the main-thread to complete the lambda.
        if (semaphore->shouldSignal.exchange(false, std::memory_order_acq_rel))
            semaphore->signal();
    });

    bool completedInTime = semaphore->wait(timeout);
    if (!completedInTime) {
        // If we timed out, prevent a later signal attempt from the lambda.
        semaphore->shouldSignal.exchange(false, std::memory_order_acq_rel);
    }
    return completedInTime ? DidTimeout::No : DidTimeout::Yes;
}

template<typename RetrieveValueType>
struct TimeoutableValue {
    // If a timeout ocurred, this will have std::nullopt.
    std::optional<RetrieveValueType> value { std::nullopt };
};

template<typename U>
inline auto retrieveValueFromMainThreadWithTimeout(U&& lambda, Seconds timeout)
{
    using RetrieveValueType = decltype(lambda());

    if (isMainThread()) {
        auto value = std::forward<U>(lambda)();
        return TimeoutableValue<RetrieveValueType> { value };
    }

    Ref<TimeoutSafeSemaphore<RetrieveValueType>> semaphore = adoptRef(*new TimeoutSafeSemaphore<RetrieveValueType>);
    ensureOnMainThread([semaphore, lambda = std::forward<U>(lambda)] () mutable {
        // Execute lambda and store result.
        semaphore->value = lambda();
        // Only signal if the calling thread didn't timeout waiting for the main-thread to complete the lambda.
        if (semaphore->shouldSignal.exchange(false, std::memory_order_acq_rel))
            semaphore->signal();
    });

    bool completedInTime = semaphore->wait(timeout);
    if (!completedInTime) {
        // If we timed out, prevent a later signal attempt from the lambda.
        semaphore->shouldSignal.exchange(false, std::memory_order_acq_rel);
        return TimeoutableValue<RetrieveValueType> { std::nullopt };
    }
    // If we completed in time, the value was written before the signal, so we can safely read it.
    return TimeoutableValue<RetrieveValueType> { semaphore->value };
}

template<typename U, typename DefaultType>
inline auto retrieveValueFromMainThreadWithTimeoutAndDefault(U&& lambda, Seconds timeout, DefaultType&& defaultValue)
{
    using RetrieveValueType = decltype(lambda());

    if (isMainThread())
        return std::forward<U>(lambda)();

    Ref<TimeoutSafeSemaphore<RetrieveValueType>> semaphore = adoptRef(*new TimeoutSafeSemaphore<RetrieveValueType>);
    ensureOnMainThread([semaphore, lambda = std::forward<U>(lambda)] () mutable {
        // Execute lambda and store result.
        semaphore->value = lambda();
        // Only signal if the calling thread didn't timeout waiting for the main-thread to complete the lambda.
        if (semaphore->shouldSignal.exchange(false, std::memory_order_acq_rel))
            semaphore->signal();
    });

    bool completedInTime = semaphore->wait(timeout);
    if (!completedInTime) {
        // If we timed out, prevent a later signal attempt from the lambda.
        semaphore->shouldSignal.exchange(false, std::memory_order_acq_rel);
        return static_cast<RetrieveValueType>(std::forward<DefaultType>(defaultValue));
    }
    // If we completed in time, the value was written before the signal, so we can safely read it.
    return *semaphore->value;
}

template<typename T, typename U> inline T retrieveValueFromMainThread(U&& lambda)
{
    std::optional<T> value;
    callOnMainThreadAndWait([&value, &lambda] {
        value = lambda();
    });
    return *value;
}

#if PLATFORM(COCOA)
template<typename T, typename U> inline T retrieveAutoreleasedValueFromMainThread(U&& lambda)
{
    RetainPtr<T> value;
    callOnMainThreadAndWait([&value, &lambda] {
        value = lambda();
    });
    return value.autorelease();
}
#endif

NODELETE bool inRenderTreeOrStyleUpdate(const Document&);

using PlatformRoleMap = HashMap<unsigned, RefPtr<StringImpl>>;

void initializeRoleMap();
PlatformRoleMap createPlatformRoleMap();
RefPtr<StringImpl> roleToPlatformString(AccessibilityRole);
#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
std::optional<AXTextMarkerRange> markerRangeFrom(NSRange, const AXCoreObject&);
#endif
Color defaultColor();

// Performs a press action on the target object identified by treeID and targetID.
// Handles the tree lookup and main thread execution. Returns true if the press succeeded.
bool performCustomActionPress(AXTreeID, AXID targetID);

// Intended to work with size-types (like IntSize) or rect-types (like LayoutRect).
template <typename SizeOrRectType>
void adjustControlSize(SizeOrRectType& sizeOrRect)
{
    // It's very common for web developers to have a "screenreader only" CSS class that makes important
    // elements like controls unrendered (e.g. via opacity:0 or CSS clipping) with a width and height
    // of 1px. VoiceOver on macOS won't draw a cursor for 1px-large elements, so enforce a minimum size of 2px.
    if (sizeOrRect.width() < 2)
        sizeOrRect.setWidth(2);
    if (sizeOrRect.height() < 2)
        sizeOrRect.setHeight(2);
}

} // namespace Accessibility

inline bool AXCoreObject::isDescendantOfObject(const AXCoreObject& axObject) const
{
    return Accessibility::findAncestor<AXCoreObject>(*this, false, [&axObject] (const AXCoreObject& object) {
        return &object == &axObject;
    }) != nullptr;
}

inline bool AXCoreObject::isAncestorOfObject(const AXCoreObject& axObject) const
{
    return this == &axObject || axObject.isDescendantOfObject(*this);
}

inline AXCoreObject* AXCoreObject::axScrollView() const
{
    return Accessibility::findAncestor(*this, true, [] (const auto& ancestor) {
        return ancestor.isScrollArea();
    });
}

inline AXCoreObject* AXCoreObject::editableAncestor() const
{
    return Accessibility::findAncestor(*this, false, [] (const auto& ancestor) {
        return ancestor.isTextControl() || ancestor.isEditableWebArea();
    });
}

inline RefPtr<AXCoreObject> AXCoreObject::highestEditableAncestor() const
{
    RefPtr editableAncestor = this->editableAncestor();
    RefPtr<AXCoreObject> previousEditableAncestor;
    while (editableAncestor) {
        if (editableAncestor == previousEditableAncestor) {
            if (RefPtr parent = editableAncestor->parentObject()) {
                editableAncestor = parent->editableAncestor();
                continue;
            }
            break;
        }
        previousEditableAncestor = editableAncestor;
        editableAncestor = editableAncestor->editableAncestor();
    }
    return previousEditableAncestor;
}

inline AXCoreObject* AXCoreObject::focusableAncestor() const
{
    return Accessibility::findAncestor(*this, false, [] (const auto& ancestor) {
        return ancestor.canSetFocusAttribute();
    });
}

inline RefPtr<AXCoreObject> AXCoreObject::clickableSelfOrAncestor(ClickHandlerFilter filter) const
{
    if (filter == ClickHandlerFilter::IncludeBody) {
        return Accessibility::clickableSelfOrAncestor(*this, [] (const AXCoreObject&) {
            return false;
        });
    }

    return Accessibility::clickableSelfOrAncestor(*this, [] (const AXCoreObject& ancestor) {
        // Stop iterating if we get to the <body>.
        return ancestor.hasBodyTag();
    });
}

inline AXCoreObject* AXCoreObject::liveRegionAncestor(bool excludeIfOff) const
{
    return Accessibility::findAncestor(*this, true, [excludeIfOff] (const auto& object) {
        return object.supportsLiveRegion(excludeIfOff);
    });
}

inline AXCoreObject* AXCoreObject::exposedTableAncestor(bool includeSelf) const
{
    return Accessibility::findAncestor(*this, includeSelf, [] (const auto& object) {
        return object.isExposableTable();
    });
}

inline bool AXCoreObject::isInImage() const
{
    return Accessibility::findAncestor<AXCoreObject>(*this, /* includeSelf */ false, [] (const AXCoreObject& ancestor) {
        return ancestor.role() == AccessibilityRole::Image;
    });
}

// Logging helpers.
WTF::TextStream& operator<<(WTF::TextStream&, AccessibilityRole);
WTF::TextStream& operator<<(WTF::TextStream&, AccessibilitySearchDirection);
WTF::TextStream& operator<<(WTF::TextStream&, AccessibilityObjectInclusion);
WTF::TextStream& operator<<(WTF::TextStream&, const AXCoreObject&);
WTF::TextStream& operator<<(WTF::TextStream&, Vector<AccessibilityText>&);
WTF::TextStream& operator<<(WTF::TextStream&, AccessibilityText);
WTF::TextStream& operator<<(WTF::TextStream&, AccessibilityTextSource);
WTF::TextStream& operator<<(WTF::TextStream&, AXRelation);
WTF::TextStream& operator<<(WTF::TextStream&, const TextUnderElementMode&);

} // namespace WebCore
