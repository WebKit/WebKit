/*
 * Copyright (C) 2017-2022 Apple Inc. All rights reserved.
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

WI.SpreadsheetCSSStyleDeclarationSection = class SpreadsheetCSSStyleDeclarationSection extends WI.View
{
    constructor(delegate, style)
    {
        console.assert(style instanceof WI.CSSStyleDeclaration, style);

        let element = document.createElement("section");
        element.classList.add("spreadsheet-css-declaration");

        super(element);

        this._delegate = delegate || null;
        this._style = style;
        this._propertiesEditor = null;
        this._selectorElements = [];
        this._groupingsContainerElement = null;
        this._groupingElements = [];
        this._nestedDeclarationsElement = null;
        this._nestedDeclarationsEditors = [];
        this._blockHeaderElements = [];
        this._editorFilterMatches = new Map;
        this._propertyVisibilityMode = null;
        this._mouseDownEditor = null;
        this._filterText = null;
        this._shouldFocusSelectorElement = false;
        this._wasEditing = false;
        this._setSelectorTextPromise = Promise.resolve();

        this._isMousePressed = false;
        this._mouseDownIndex = NaN;
        this._mouseDownPoint = null;
        this._boundHandleWindowMouseMove = null;
    }

    // Public

    get style() { return this._style; }

    get editable()
    {
        return this._style.editable;
    }

    // The declarations of the nested declarations rules of the rule can be edited too.
    get hasLockedStyle()
    {
        return this._style.locked || this._nestedDeclarationsEditors.some((editor) => editor.style.locked);
    }

    set propertyVisibilityMode(propertyVisibilityMode)
    {
        this._propertyVisibilityMode = propertyVisibilityMode;
        for (let editor of this._editors)
            editor.propertyVisibilityMode = propertyVisibilityMode;
    }

    initialLayout()
    {
        super.initialLayout();

        let iconClassName = null;
        switch (this._style.type) {
        case WI.CSSStyleDeclaration.Type.Rule:
            console.assert(this._style.ownerRule);
            if (this._style.inherited) {
                iconClassName = "inherited-style-rule-icon";
                break;
            }

            switch (this._style.ownerRule.type) {
            case WI.CSSStyleSheet.Type.Author:
                iconClassName = "author-style-rule-icon";
                break;
            case WI.CSSStyleSheet.Type.User:
                iconClassName = "user-style-rule-icon";
                break;
            case WI.CSSStyleSheet.Type.UserAgent:
                iconClassName = "user-agent-style-rule-icon";
                break;
            case WI.CSSStyleSheet.Type.Inspector:
                iconClassName = "inspector-style-rule-icon";
                break;
            }
            break;
        case WI.CSSStyleDeclaration.Type.Inline:
        case WI.CSSStyleDeclaration.Type.Attribute:
            if (this._style.inherited)
                iconClassName = "inherited-element-style-rule-icon";
            else
                iconClassName = WI.DOMTreeElementPathComponent.DOMElementIconStyleClassName;
            break;
        }
        console.assert(iconClassName);
        this._element.classList.add("has-icon", iconClassName);

        this._headerElement = this._element.appendChild(document.createElement("div"));
        this._headerElement.classList.add("header");

        this._styleOriginView = new WI.StyleOriginView();
        this._headerElement.append(this._styleOriginView.element);

        this._selectorElement = document.createElement("span");
        this._selectorElement.classList.add("selector");
        this._selectorElement.addEventListener("mouseenter", this._highlightNodesWithSelector.bind(this));
        this._selectorElement.addEventListener("mouseleave", this._hideDOMNodeHighlight.bind(this));
        this._headerElement.append(this._selectorElement);

        this._openBrace = document.createElement("span");
        this._openBrace.classList.add("open-brace");
        this._openBrace.textContent = " {";
        this._headerElement.append(this._openBrace);

        if (this._style.selectorEditable) {
            this._selectorTextField = new WI.SpreadsheetRuleHeaderField(this, this._selectorElement);
            this._selectorTextField.addEventListener(WI.SpreadsheetRuleHeaderField.Event.StartedEditing, this._handleSpreadsheetSelectorFieldStartedEditing, this);
            this._selectorTextField.addEventListener(WI.SpreadsheetRuleHeaderField.Event.StoppedEditing, this._handleSpreadsheetSelectorFieldStoppedEditing, this);

            this._selectorElement.tabIndex = 0;
        }

        this._propertiesEditor = new WI.SpreadsheetCSSStyleDeclarationEditor(this, this._style);
        this._propertiesEditor.element.classList.add("properties");
        this._propertiesEditor.addEventListener(WI.SpreadsheetCSSStyleDeclarationEditor.Event.FilterApplied, this._handleEditorFilterApplied, this);

        this._closeBrace = document.createElement("span");
        this._closeBrace.classList.add("close-brace");
        this._closeBrace.textContent = "}";


        this.addSubview(this._propertiesEditor);
        this._propertiesEditor.needsLayout();

        // Like in the style sheet, the nested group rules of a style rule are in it, with their declarations.
        this._nestedDeclarationsElement = this._element.appendChild(document.createElement("div"));
        this._nestedDeclarationsElement.className = "nested-declarations";

        this._element.append(this._closeBrace);

        if (!this._style.editable)
            this._element.classList.add("locked");
        else if (!this._style.ownerRule)
            this._element.classList.add("selector-locked");

        this.element.addEventListener("mousedown", this._handleMouseDown.bind(this));

        if (this._style.editable) {
            this.element.addEventListener("click", this._handleClick.bind(this));

            if (WI.FileUtilities.canSave(WI.FileUtilities.SaveMode.SingleFile)) {
                new WI.KeyboardShortcut(WI.KeyboardShortcut.Modifier.CommandOrControl, "S", this._save.bind(this), this._element);
                new WI.KeyboardShortcut(WI.KeyboardShortcut.Modifier.CommandOrControl | WI.KeyboardShortcut.Modifier.Shift, "S", this._save.bind(this), this._element);
            }
        }
    }

    layout()
    {
        super.layout();

        this._styleOriginView.update(this._style);
        this._renderSelector();
        this._renderGroupings();
        this._renderNestedDeclarations();

        if (this._shouldFocusSelectorElement)
            this.startEditingRuleSelector();
    }

    startEditingFirstGroupingOrRuleSelector()
    {
        for (let groupingTextElement of this._groupingElements) {
            if (groupingTextElement.associatedTextField) {
                groupingTextElement.associatedTextField.startEditing();
                return;
            }
        }

        this.startEditingRuleSelector();
    }

    startEditingRuleSelector()
    {
        if (!this._selectorElement) {
            this._shouldFocusSelectorElement = true;
            return;
        }

        this._shouldFocusSelectorElement = false;

        if (this._style.selectorEditable)
            this._selectorTextField.startEditing();
        else
            this._propertiesEditor.startEditingFirstProperty();
    }

    startEditingLastField()
    {
        this._startEditingField(this._editableFields.at(-1), -1);
    }

    highlightProperty(property)
    {
        // When navigating from the Computed panel to the Styles panel, the latter
        // could be empty. Layout all properties so they can be highlighted.
        if (!this.didInitialLayout)
            this.updateLayout();

        for (let editor of this._editors) {
            if (editor.style !== property.ownerStyle)
                continue;

            editor.updateLayout();
            if (editor.highlightProperty(property)) {
                this._element.scrollIntoView();
                return true;
            }
        }

        return false;
    }

    deselectProperties()
    {
        for (let editor of this._editors)
            editor.deselectProperties();
    }

    // SpreadsheetRuleHeaderField delegate

    spreadsheetRuleHeaderFieldDidCommit(textField, changed)
    {
        if (textField === this._selectorTextField) {
            this._handleSpreadsheetSelectorFieldDidCommit(changed);
            return;
        }

        if (this._groupingElements.includes(textField.element) || this._blockHeaderElements.includes(textField.element)) {
            this._handleSpreadsheetGroupingFieldDidCommit(textField, changed);
            return;
        }

        console.assert(false, textField);
    }

    spreadsheetRuleHeaderFieldWillNavigate(textField, direction)
    {
        console.assert(direction);

        if (textField === this._selectorTextField) {
            this._handleSpreadsheetSelectorFieldWillNavigate(direction);
            return;
        }

        if (this._groupingElements.includes(textField.element)) {
            this._handleSpreadsheetGroupingFieldWillNavigate(textField, direction);
            return;
        }

        if (this._blockHeaderElements.includes(textField.element)) {
            this._startEditingAdjacentField(textField, direction === "forward" ? 1 : -1);
            return;
        }

        console.assert(false, textField, direction);
    }

    spreadsheetRuleHeaderFieldDidDiscard(textField)
    {
        if (textField === this._selectorTextField) {
            this._discardSelectorChange();
            return;
        }

        if (this._groupingElements.includes(textField.element) || this._blockHeaderElements.includes(textField.element)) {
            this._handleSpreadsheetGroupingFieldDidDiscard(textField);
            return;
        }

        console.assert(false, textField);
    }

    // SpreadsheetCSSStyleDeclarationEditor delegate

    spreadsheetCSSStyleDeclarationEditorStartEditingRuleSelector()
    {
        // The nested declarations rules have no selector of their own, so this goes to the field before them.
        let editor = this._nestedDeclarationsEditors.find((editor) => editor.element.contains(document.activeElement));
        if (editor) {
            this._startEditingAdjacentField(editor, -1);
            return;
        }

        this.startEditingRuleSelector();
    }

    spreadsheetCSSStyleDeclarationEditorStartEditingAdjacentRule(editor, delta)
    {
        this._startEditingAdjacentField(editor, delta);
    }

    spreadsheetCSSStyleDeclarationEditorPropertyBlur(event, property)
    {
        if (!this._isMousePressed)
            this._editorForElement(property.element)?.deselectProperties();
    }

    spreadsheetCSSStyleDeclarationEditorPropertyMouseEnter(event, property)
    {
        if (!this._isMousePressed || !this._mouseDownEditor?.element.contains(property.element))
            return;

        let index = parseInt(property.element.dataset.propertyIndex);
        this._mouseDownEditor.selectProperties(this._mouseDownIndex, index);
    }

    spreadsheetCSSStyleDeclarationEditorSelectProperty(property)
    {
        if (this._delegate && this._delegate.spreadsheetCSSStyleDeclarationSectionSelectProperty)
            this._delegate.spreadsheetCSSStyleDeclarationSectionSelectProperty(property);
    }

    spreadsheetCSSStyleDeclarationEditorSetAllPropertyVisibilityMode(editor, propertyVisibilityMode)
    {
        this._delegate?.spreadsheetCSSStyleDeclarationSectionSetAllPropertyVisibilityMode?.(this, propertyVisibilityMode);
    }

    spreadsheetCSSStyleDeclarationEditorStyleLockedChanged(editor, locked)
    {
        // The nested declarations aren't rendered again while one of them is edited.
        if (!locked)
            this.needsLayout();

        this._delegate?.spreadsheetCSSStyleDeclarationSectionStyleLockedChanged(this, locked);
    }

    applyFilter(filterText)
    {
        this._filterText = filterText;

        if (!this.didInitialLayout)
            return;

        this._element.classList.remove(WI.GeneralStyleDetailsSidebarPanel.NoFilterMatchInSectionClassName);

        // The editor of the declarations of the rule is the last one, since it tells whether the section matches.
        for (let editor of this._nestedDeclarationsEditors)
            editor.applyFilter(this._filterText);
        this._propertiesEditor.applyFilter(this._filterText);
    }

    // Private

    _discardSelectorChange()
    {
        // Re-render selector for syntax highlighting.
        this._renderSelector();
    }

    // The editor of the declarations of the rule, then the ones of its nested declarations rules, in their order.
    get _editors()
    {
        return [this._propertiesEditor, ...this._nestedDeclarationsEditors];
    }

    _editorForElement(element)
    {
        return this._editors.find((editor) => editor.element.contains(element)) || null;
    }

    // The fields where editing can start, in their order: the declarations of the rule, then the headers of its nested group
    // rules and their declarations.
    get _editableFields()
    {
        let fields = [this._propertiesEditor];
        for (let element of this._nestedDeclarationsElement.querySelectorAll(".block-header > .spreadsheet-rule-header-field, .spreadsheet-style-declaration-editor")) {
            if (element.associatedTextField) {
                fields.push(element.associatedTextField);
                continue;
            }

            let editor = this._nestedDeclarationsEditors.find((editor) => editor.element === element);
            if (editor?.style.editable)
                fields.push(editor);
        }
        return fields;
    }

    _startEditingAdjacentField(field, delta)
    {
        let fields = this._editableFields;
        let adjacentField = fields[fields.indexOf(field) + delta];
        if (!adjacentField) {
            this._delegate?.spreadsheetCSSStyleDeclarationSectionStartEditingAdjacentRule?.(this, delta);
            return;
        }

        this._startEditingField(adjacentField, delta);
    }

    _startEditingField(field, delta)
    {
        if (field instanceof WI.SpreadsheetRuleHeaderField)
            field.startEditing();
        else if (delta > 0)
            field.startEditingFirstProperty();
        else
            field.startEditingLastProperty();
    }

    _renderNestedDeclarations()
    {
        // The editors update their declarations themselves, so they are only created again when the rules change, and not while
        // one of their declarations is edited.
        let rules = this._style.ownerRule?.nestedDeclarationsRules || [];
        if (Array.shallowEqual(this._nestedDeclarationsEditors.map((editor) => editor.style), rules.map((rule) => rule.style)))
            return;
        if (this.hasLockedStyle)
            return;

        for (let editor of this._nestedDeclarationsEditors) {
            this.removeSubview(editor);
            editor.style = null;
        }
        this._nestedDeclarationsElement.removeChildren();
        this._blockHeaderElements = [];
        this._editorFilterMatches.clear();

        // The rules are in the order of the style sheet, so the ones in the same group rule are next to each other.
        let blocks = [];
        let openBlocks = [];
        let isSameGrouping = (a, b) => a === b || (a.id && b.id && Object.shallowEqual(a.id, b.id));
        this._nestedDeclarationsEditors = rules.map((rule) => {
            // The groupings are innermost first, and the ones before the style rule are the group rules containing the rule.
            let groupings = rule.groupings.slice(0, rule.groupings.findIndex((grouping) => grouping.type === WI.CSSGrouping.Type.StyleRule)).toReversed();
            let depth = 0;
            while (depth < openBlocks.length && depth < groupings.length && isSameGrouping(openBlocks[depth].grouping, groupings[depth]))
                ++depth;
            openBlocks.length = depth;
            for (let grouping of groupings.slice(depth)) {
                let block = this._createNestedBlock(openBlocks.at(-1)?.contentsElement || this._nestedDeclarationsElement, grouping);
                blocks.push(block);
                openBlocks.push(block);
            }

            // The declarations of a group rule whose condition isn't true don't apply.
            if (rule.matches) {
                for (let block of openBlocks)
                    block.matches = true;
            }

            let editor = new WI.SpreadsheetCSSStyleDeclarationEditor(this, rule.style);
            editor.element.classList.toggle("not-matching", !rule.matches);
            if (this._propertyVisibilityMode)
                editor.propertyVisibilityMode = this._propertyVisibilityMode;
            editor.addEventListener(WI.SpreadsheetCSSStyleDeclarationEditor.Event.FilterApplied, (event) => {
                this._editorFilterMatches.set(editor, event.data.matches);
            });
            (openBlocks.at(-1)?.contentsElement || this._nestedDeclarationsElement).append(editor.element);
            this.addSubview(editor);
            return editor;
        });

        for (let block of blocks)
            block.element.classList.toggle("not-matching", !block.matches);

        if (this._filterText)
            this.applyFilter(this._filterText);
    }

    _createNestedBlock(parentElement, grouping)
    {
        let blockElement = parentElement.appendChild(document.createElement("div"));
        blockElement.className = "block";

        let headerElement = blockElement.appendChild(document.createElement("div"));
        headerElement.className = "block-header";
        if (grouping.prefix)
            headerElement.append(grouping.prefix + (grouping.text ? " " : ""));

        if (grouping.text) {
            let groupingTextElement = headerElement.appendChild(document.createElement("span"));
            groupingTextElement.textContent = grouping.text;
            groupingTextElement.representedGrouping = grouping;
            if (grouping.editable) {
                // Used by _editableFields to allow tabbing to the headers of the blocks.
                groupingTextElement.associatedTextField = new WI.SpreadsheetRuleHeaderField(this, groupingTextElement);
                grouping.addEventListener(WI.CSSGrouping.Event.TextChanged, (event) => {
                    groupingTextElement.textContent = grouping.text;
                }, this);
            }
            this._blockHeaderElements.push(groupingTextElement);
        }

        let openBraceElement = headerElement.appendChild(document.createElement("span"));
        openBraceElement.className = "open-brace";
        openBraceElement.textContent = " {";

        let contentsElement = blockElement.appendChild(document.createElement("div"));
        contentsElement.className = "block-contents";

        let footerElement = blockElement.appendChild(document.createElement("div"));
        footerElement.className = "block-footer";
        footerElement.textContent = "}";

        return {grouping, element: blockElement, contentsElement, matches: false};
    }

    _renderGroupings()
    {
        this._groupingElements = [];

        let groupings = this._renderedGroupings;

        this._element.style.setProperty("--css-declaration-nesting-depth", groupings.length);

        if (!groupings.length) {
            this._groupingsContainerElement?.remove();
            this._groupingCloseBracesElement?.remove();
            return;
        }

        if (!this._groupingsContainerElement) {
            this._groupingsContainerElement = document.createElement("div");
            this._groupingsContainerElement.classList.add("header-groupings");
        } else
            this._groupingsContainerElement.removeChildren();

        if (!this._groupingCloseBracesElement) {
            this._groupingCloseBracesElement = document.createElement("div");
            this._groupingCloseBracesElement.classList.add("grouping-close-braces");
        } else
            this._groupingCloseBracesElement.removeChildren();

        for (let depth = 0; depth < groupings.length; ++depth) {
            let grouping = groupings[depth];

            let groupingTypeElement = this._groupingsContainerElement.appendChild(document.createElement("div"));
            groupingTypeElement.classList.add("grouping");
            groupingTypeElement.style.setProperty("--grouping-depth", depth);

            if (grouping.text) {
                if (grouping.prefix)
                    groupingTypeElement.textContent = grouping.prefix + " ";

                let groupingTextElement = groupingTypeElement.appendChild(document.createElement("span"));
                groupingTextElement.textContent = grouping.text;
                groupingTextElement.representedGrouping = grouping;

                if (grouping.editable) {
                    let groupingTextField = new WI.SpreadsheetRuleHeaderField(this, groupingTextElement);

                    grouping.addEventListener(WI.CSSGrouping.Event.TextChanged, function(event) {
                        groupingTextElement.textContent = grouping.text;
                    }, this);

                    // Used by _handleSpreadsheetGroupingFieldWillNavigate to allow tabbing between grouping editors.
                    groupingTextElement.associatedTextField = groupingTextField;
                }

                this._groupingElements.push(groupingTextElement);
            } else
                groupingTypeElement.textContent = grouping.prefix;

            // Setting `textContent` above clears any existing child, so place the icon afterwards.
            if (!depth)
                groupingTypeElement.prepend(this._ensureIconElement());

            let openBraceElement = groupingTypeElement.appendChild(document.createElement("span"));
            openBraceElement.classList.add("open-brace");
            openBraceElement.textContent = " {";

            let closeBraceElement = document.createElement("div");
            closeBraceElement.classList.add("grouping-close-brace");
            closeBraceElement.style.setProperty("--grouping-depth", depth);
            closeBraceElement.textContent = "}";
            this._groupingCloseBracesElement.prepend(closeBraceElement);
        }

        this._element.insertBefore(this._groupingsContainerElement, this._headerElement);
        this._element.append(this._groupingCloseBracesElement);
    }

    // The groupings that get rendered, ordered outermost first. `WI.CSSStyleDeclaration.prototype.groupings`
    // is ordered innermost first and can contain groupings with nothing to show.
    get _renderedGroupings()
    {
        return this._style.groupings.filter((grouping) => grouping.prefix || grouping.text).reverse();
    }

    _ensureIconElement()
    {
        if (!this._iconElement) {
            this._iconElement = document.createElement("img");
            this._iconElement.classList.add("icon");
            WI.addMouseDownContextMenuHandlers(this._iconElement, this._populateIconElementContextMenu.bind(this));
        }

        return this._iconElement;
    }

    _renderSelector()
    {
        this._selectorElement.removeChildren();
        this._selectorElements = [];

        let appendSelector = (selector, matched) => {
            console.assert(selector instanceof WI.CSSSelector);

            let selectorElement = this._selectorElement.appendChild(document.createElement("span"));
            selectorElement.textContent = selector.text;

            if (matched)
                selectorElement.classList.add(WI.SpreadsheetCSSStyleDeclarationSection.MatchedSelectorElementStyleClassName);

            if (selector.specificity) {
                let specificity = selector.specificity.map((number) => number.toLocaleString());
                let tooltip = WI.UIString("Specificity: (%d, %d, %d)").format(...specificity);
                if (selector.dynamic) {
                    tooltip += "\n";
                    if (this._style.inherited)
                        tooltip += WI.UIString("Dynamically calculated for the parent element");
                    else
                        tooltip += WI.UIString("Dynamically calculated for the selected element");
                }
                selectorElement.title = tooltip;
            } else if (selector.dynamic) {
                let tooltip = WI.UIString("Specificity: No value for selected element");
                tooltip += "\n";
                tooltip += WI.UIString("Dynamically calculated for the selected element and did not match");
                selectorElement.title = tooltip;
            }

            this._selectorElements.push(selectorElement);
        };

        let appendSelectorTextKnownToMatch = (selectorText) => {
            let selectorElement = this._selectorElement.appendChild(document.createElement("span"));
            selectorElement.textContent = selectorText;
            selectorElement.classList.add(WI.SpreadsheetCSSStyleDeclarationSection.MatchedSelectorElementStyleClassName);

            this._selectorElements.push(selectorElement);
        };

        if (!this._renderedGroupings.length)
            this._selectorElement.appendChild(this._ensureIconElement());

        switch (this._style.type) {
        case WI.CSSStyleDeclaration.Type.Rule:
            console.assert(this._style.ownerRule);

            var hasMatchingPseudoSelector = false;

            var selectors = this._style.ownerRule.selectors;
            if (selectors.length) {
                for (let i = 0; i < selectors.length; ++i) {
                    let matched = this._style.ownerRule.matchedSelectorIndices.includes(i);
                    if (matched && selectors[i].isPseudoSelector())
                        hasMatchingPseudoSelector = true;

                    appendSelector(selectors[i], matched);
                    if (i < selectors.length - 1)
                        this._selectorElement.append(", ");
                }
            } else if (!this._style.ownerRule.isImplicitlyNested) {
                // A nested declarations rule has no selector of its own. The groupings rendered above,
                // including the nesting parent style rule, provide the context for its declarations.
                appendSelectorTextKnownToMatch(this._style.ownerRule.selectorText);
            }

            this._element.classList.toggle("pseudo-selector", hasMatchingPseudoSelector);
            break;

        case WI.CSSStyleDeclaration.Type.Inline: {
            this._selectorElement.classList.add("style-attribute");
            let wrapper = this._selectorElement.appendChild(document.createElement("span"));
            wrapper.textContent = WI.UIString("Style Attribute", "CSS properties defined via HTML style attribute");
            break;
        }

        case WI.CSSStyleDeclaration.Type.Attribute:
            appendSelectorTextKnownToMatch(this._style.node.displayName);
            break;
        }

        if (this._filterText)
            this.applyFilter(this._filterText);
    }

    _save(event)
    {
        event.stop();

        if (this._style.type !== WI.CSSStyleDeclaration.Type.Rule) {
            // FIXME: Can't save CSS inside <style></style> <https://webkit.org/b/150357>
            InspectorFrontendHost.beep();
            return;
        }

        console.assert(this._style.ownerRule instanceof WI.CSSRule);
        console.assert(this._style.ownerRule.sourceCodeLocation instanceof WI.SourceCodeLocation);

        let sourceCode = this._style.ownerRule.sourceCodeLocation.sourceCode;
        if (sourceCode.type !== WI.Resource.Type.StyleSheet) {
            // FIXME: Can't save CSS inside style="" <https://webkit.org/b/150357>
            InspectorFrontendHost.beep();
            return;
        }

        let url;
        if (sourceCode.urlComponents.scheme === "data") {
            let mainResource = WI.networkManager.mainFrame.mainResource;
            if (mainResource.urlComponents.lastPathComponent.endsWith(".html"))
                url = mainResource.url.replace(/\.html$/, "-data.css");
            else {
                let pathDirectory = mainResource.url.slice(0, -mainResource.urlComponents.lastPathComponent.length);
                url = pathDirectory + "data.css";
            }
        } else
            url = sourceCode.url;

        let forceSaveAs = event.shiftKey;
        WI.FileUtilities.save(WI.FileUtilities.SaveMode.SingleFile, {url, content: sourceCode.content}, forceSaveAs);
    }

    _handleMouseDown(event)
    {
        if (event.button !== 0)
            return;

        this._wasEditing = this._editors.some((editor) => editor.editing) || document.activeElement === this._selectorElement;

        // The declarations of the nested declarations rules have their own editors.
        let propertyElement = event.target.closest(".property");
        let editor = propertyElement && this._editorForElement(propertyElement);
        if (!editor)
            return;

        this._mouseDownEditor = editor;
        this._isMousePressed = true;

        // Disable text selection on mousemove.
        event.preventDefault();

        // Canceling mousedown event prevents blur event from firing on the previously focused element.
        if (this._wasEditing && document.activeElement)
            document.activeElement.blur();

        // Prevent name/value fields from editing when properties selected.
        window.addEventListener("click", this._handleWindowClick.bind(this), {capture: true, once: true});

        let propertyIndex = parseInt(propertyElement.dataset.propertyIndex);
        if (event.shiftKey && editor.hasSelectedProperties())
            editor.extendSelectedProperties(propertyIndex);
        else {
            for (let otherEditor of this._editors)
                otherEditor.deselectProperties();
            this._mouseDownPoint = WI.Point.fromEvent(event);
            if (!this._boundHandleWindowMouseMove)
                this._boundHandleWindowMouseMove = this._handleWindowMouseMove.bind(this);
            window.addEventListener("mousemove", this._boundHandleWindowMouseMove);
        }

        if (propertyElement.parentNode) {
            this._mouseDownIndex = propertyIndex;
            this._element.classList.add("selecting");
        } else
            this._stopSelection();
    }

    _populateIconElementContextMenu(contextMenu)
    {
        contextMenu.appendItem(WI.UIString("Copy Rule"), () => {
            InspectorFrontendHost.copyText(this._style.generateFormattedText({includeGroupingsAndSelectors: true, multiline: true}));
        });

        if (this._style.editable && this._style.properties.length) {
            let shouldDisable = this._style.properties.some((property) => property.enabled);
            contextMenu.appendItem(shouldDisable ? WI.UIString("Disable Rule") : WI.UIString("Enable Rule"), () => {
                for (let property of this._style.properties)
                    property.commentOut(shouldDisable);
                this._style.markUndoableState();
            });
        }

        if (!this._style.inherited && !this._style.ownerRule?.isImplicitlyNested && !this._style.groupings.some((grouping) => grouping.type === WI.CSSGrouping.Type.KeyframesRule) && InspectorBackend.hasCommand("CSS.addRule")) {
            let generateSelector = () => {
                if (this._style.type === WI.CSSStyleDeclaration.Type.Attribute)
                    return this._style.node.displayName;
                return this._style.selectorText;
            };

            let createNewRule = (selector, text) => {
                if (this._delegate && this._delegate.spreadsheetCSSStyleDeclarationSectionAddNewRule)
                    this._delegate.spreadsheetCSSStyleDeclarationSectionAddNewRule(this, selector, text);
                else
                    this._style.nodeStyles.addRule(selector, text);
            };

            contextMenu.appendSeparator();

            contextMenu.appendItem(WI.UIString("Duplicate Selector"), () => {
                createNewRule(generateSelector());
            });

            if (!WI.CSSManager.PseudoElementNames.some((className) => this._style.selectorText.includes(":" + className))) {
                let addPseudoRule = (pseudoSelector, text) => {
                    let selector;
                    if (this._style.ownerRule)
                        selector = this._style.ownerRule.selectors.map((selector) => selector.text + pseudoSelector).join(", ");
                    else
                        selector = generateSelector() + pseudoSelector;
                    createNewRule(selector, text);
                };

                if (WI.cssManager.canForcePseudoClass() && Object.values(WI.CSSManager.ForceablePseudoClass).every((className) => !this._style.selectorText.includes(":" + className))) {
                    contextMenu.appendSeparator();

                    for (let pseudoClass of Object.values(WI.CSSManager.ForceablePseudoClass)) {
                        if (!WI.cssManager.canForcePseudoClass(pseudoClass))
                            continue;

                        if (pseudoClass === WI.CSSManager.ForceablePseudoClass.Visited && this._style.node.nodeName() !== "A")
                            continue;

                        let pseudoClassSelector = ":" + pseudoClass;
                        contextMenu.appendItem(WI.UIString("Add %s Rule").format(pseudoClassSelector), () => {
                            this._style.node.setPseudoClassEnabled(pseudoClass, true);

                            addPseudoRule(pseudoClassSelector);
                        });
                    }
                }

                if (this._style.type === WI.CSSStyleDeclaration.Type.Rule) {
                    contextMenu.appendSeparator();

                    for (let pseudoElement of WI.CSSManager.PseudoElementNames) {
                        let pseudoElementSelector = "::" + pseudoElement;
                        contextMenu.appendItem(WI.UIString("Create %s Rule").format(pseudoElementSelector), () => {
                            addPseudoRule(pseudoElementSelector, "content: \"\";");
                        });
                    }
                }
            }
        }

        if (this._style.ownerRule && this._style.ownerRule.sourceCodeLocation) {
            contextMenu.appendSeparator();

            let label;
            let sourceCode = this._style.ownerRule.sourceCodeLocation.displaySourceCode;
            if (sourceCode instanceof WI.CSSStyleSheet || (sourceCode instanceof WI.Resource && sourceCode.type === WI.Resource.Type.StyleSheet))
                label = WI.UIString("Reveal in Style Sheet");
            else
                label = WI.UIString("Reveal in Sources Tab");
            contextMenu.appendItem(label, () => {
                WI.showSourceCodeLocation(this._style.ownerRule.sourceCodeLocation, {
                    ignoreNetworkTab: true,
                    ignoreSearchTab: true,
                    initiatorHint: WI.TabBrowser.TabNavigationInitiator.ContextMenu,
                });
            });
        }
    }

    _handleWindowClick(event)
    {
        if (this._mouseDownEditor?.hasSelectedProperties()) {
            // Don't start editing name/value if there's selection.
            event.stop();
        }
        this._stopSelection();
    }

    _handleWindowMouseMove(event)
    {
        console.assert(this._mouseDownPoint);

        if (this._mouseDownPoint.distance(WI.Point.fromEvent(event)) < 8)
            return;

        if (this._mouseDownEditor && !this._mouseDownEditor.hasSelectedProperties()) {
            console.assert(!isNaN(this._mouseDownIndex));
            this._mouseDownEditor.selectProperties(this._mouseDownIndex, this._mouseDownIndex);
        }

        window.removeEventListener("mousemove", this._boundHandleWindowMouseMove);
        this._mouseDownPoint = null;
    }

    _handleClick(event)
    {
        let mouseDownEditor = this._mouseDownEditor;
        this._stopSelection();

        if (this._wasEditing || this._editors.some((editor) => editor.hasSelectedProperties()))
            return;

        if (window.getSelection().type === "Range")
            return;

        // Like for the declarations of the rule, clicking a nested declaration adds one after it, and clicking the header or the
        // footer of a block adds one at its start or its end.
        if (this._nestedDeclarationsElement.contains(event.target)) {
            if (mouseDownEditor && event.target.classList.contains(WI.SpreadsheetStyleProperty.StyleClassName)) {
                event.stop();
                mouseDownEditor.addBlankProperty(parseInt(event.target.dataset.propertyIndex) + 1);
                return;
            }

            let blockElement = event.target.closest(".block-header, .block-footer")?.parentElement;
            let blockEditors = this._nestedDeclarationsEditors.filter((editor) => editor.element.parentElement === blockElement?.querySelector(":scope > .block-contents") && editor.style.editable);
            if (blockEditors.length && !event.target.closest(".spreadsheet-rule-header-field")) {
                event.stop();
                if (event.target.closest(".block-header"))
                    blockEditors[0].addBlankProperty(0);
                else {
                    const appendAfterLast = -1;
                    blockEditors.at(-1).addBlankProperty(appendAfterLast);
                }
            }
            return;
        }

        event.stop();

        if (event.target.classList.contains(WI.SpreadsheetStyleProperty.StyleClassName)) {
            let propertyIndex = parseInt(event.target.dataset.propertyIndex);
            this._propertiesEditor.addBlankProperty(propertyIndex + 1);
            return;
        }

        if (event.target === this._headerElement || event.target === this._openBrace) {
            this._propertiesEditor.addBlankProperty(0);
            return;
        }

        if (event.target === this._element || event.target === this._closeBrace) {
            const appendAfterLast = -1;
            this._propertiesEditor.addBlankProperty(appendAfterLast);
        }
    }

    _stopSelection()
    {
        this._isMousePressed = false;
        this._mouseDownIndex = NaN;
        this._element.classList.remove("selecting");

        // "copy" and "cut" events won't fire on SpreadsheetCSSStyleDeclarationEditor unless it has text selected.
        // Placing a text caret inside of a property has no visible effects but it allows the events to fire.
        (this._mouseDownEditor || this._propertiesEditor).placeTextCaretInFocusedProperty();
        this._mouseDownEditor = null;

        window.removeEventListener("mousemove", this._boundHandleWindowMouseMove);
        this._mouseDownPoint = null;
    }

    _highlightNodesWithSelector()
    {
        let node = this._style.node;

        // Inline styles, nested declarations rules, and keyframes have no selector of their own to match other nodes with.
        let selectorText = this._style.ownerRule?.selectors.length ? this._selectorElement.textContent.trim() : "";
        if (!selectorText) {
            node.highlight();
            return;
        }

        WI.domManager.highlightSelector(selectorText, node);
    }

    _hideDOMNodeHighlight()
    {
        WI.domManager.hideDOMNodeHighlight();
    }

    _handleEditorFilterApplied(event)
    {
        let lowerCaseFilterText = this._filterText.toLowerCase();

        let matchesGrouping = false;
        for (let groupingElement of this._groupingElements) {
            groupingElement.parentElement.classList.remove(WI.GeneralStyleDetailsSidebarPanel.FilterMatchSectionClassName);

            // Check the parent element to also include the grouping type in the search.
            if (groupingElement.parentElement.textContent.toLowerCase().includes(lowerCaseFilterText)) {
                groupingElement.parentElement.classList.add(WI.GeneralStyleDetailsSidebarPanel.FilterMatchSectionClassName);
                matchesGrouping = true;
            }
        }

        let matchesSelector = false;
        for (let selectorElement of this._selectorElements) {
            selectorElement.classList.remove(WI.GeneralStyleDetailsSidebarPanel.FilterMatchSectionClassName);

            if (selectorElement.textContent.toLowerCase().includes(lowerCaseFilterText)) {
                selectorElement.classList.add(WI.GeneralStyleDetailsSidebarPanel.FilterMatchSectionClassName);
                matchesSelector = true;
            }
        }

        let matchesNestedDeclarations = Array.from(this._editorFilterMatches.values()).some((matches) => matches);
        for (let headerElement of this._blockHeaderElements) {
            let headerMatches = headerElement.parentElement.textContent.toLowerCase().includes(lowerCaseFilterText);
            headerElement.parentElement.classList.toggle(WI.GeneralStyleDetailsSidebarPanel.FilterMatchSectionClassName, headerMatches);
            matchesNestedDeclarations ||= headerMatches;
        }

        let matches = event.data.matches || matchesGrouping || matchesSelector || matchesNestedDeclarations;
        if (!matches)
            this._element.classList.add(WI.GeneralStyleDetailsSidebarPanel.NoFilterMatchInSectionClassName);

        this.dispatchEventToListeners(WI.SpreadsheetCSSStyleDeclarationSection.Event.FilterApplied, {matches});
    }

    _handleSpreadsheetSelectorFieldStartedEditing(event)
    {
        this._headerElement.classList.add("editing-selector");
    }

    _handleSpreadsheetSelectorFieldStoppedEditing(event)
    {
        this._headerElement.classList.remove("editing-selector");
    }

    _handleSpreadsheetSelectorFieldDidCommit(changed)
    {
        let selectorText = this._selectorElement.textContent.trim();
        if (selectorText && changed) {
            this.dispatchEventToListeners(WI.SpreadsheetCSSStyleDeclarationSection.Event.SelectorOrGroupingWillChange);
            this._setSelectorTextPromise = this._style.ownerRule.setSelectorText(selectorText).finally(this._renderSelector.bind(this));
        } else
            this._discardSelectorChange();
    }

    _handleSpreadsheetSelectorFieldWillNavigate(direction)
    {
        if (direction === "forward")
            this._setSelectorTextPromise.then(() => this._propertiesEditor.startEditingFirstProperty());
        else if (direction === "backward") {
            for (let i = this._groupingElements.length - 1; i >= 0; --i) {
                let groupingElementTextField = this._groupingElements[i].associatedTextField;
                if (groupingElementTextField) {
                    groupingElementTextField.startEditing();
                    return;
                }
            }
            if (this._delegate.spreadsheetCSSStyleDeclarationSectionStartEditingAdjacentRule) {
                const delta = -1;
                this._delegate.spreadsheetCSSStyleDeclarationSectionStartEditingAdjacentRule(this, delta);
            } else
                this._setSelectorTextPromise.then(() => this._propertiesEditor.startEditingLastProperty());
        }
    }

    _handleSpreadsheetGroupingFieldDidCommit(textField, changed)
    {
        let groupingTextElement = textField.element;
        let text = groupingTextElement.textContent.trim();

        if (!changed || !text) {
            this._handleSpreadsheetGroupingFieldDidDiscard(textField);
            return;
        }

        this.dispatchEventToListeners(WI.SpreadsheetCSSStyleDeclarationSection.Event.SelectorOrGroupingWillChange);
        groupingTextElement.representedGrouping.setText(text).catch((error) => {}).finally(() => {
            groupingTextElement.textContent = groupingTextElement.representedGrouping.text || "";
        });
    }

    _handleSpreadsheetGroupingFieldWillNavigate(textField, direction)
    {
        let groupingTextElement = textField.element;
        let directionOffset = direction === "forward" ? 1 : -1;
        let currentGroupingIndex = this._groupingElements.indexOf(groupingTextElement);
        console.assert(currentGroupingIndex >= 0);

        let newGroupingIndex = currentGroupingIndex + directionOffset;

        while (newGroupingIndex >= 0 && newGroupingIndex < this._groupingElements.length) {
            if (this._groupingElements[newGroupingIndex].associatedTextField)
                break;

            newGroupingIndex += directionOffset;
        }

        if (newGroupingIndex < 0) {
            if (this._delegate?.spreadsheetCSSStyleDeclarationSectionStartEditingAdjacentRule)
                this._delegate.spreadsheetCSSStyleDeclarationSectionStartEditingAdjacentRule(this, directionOffset);
            else
                this._propertiesEditor.startEditingLastProperty();

            return;
        }

        if (newGroupingIndex >= this._groupingElements.length) {
            if (this._selectorTextField)
                this._selectorTextField.startEditing();
            else
                this._propertiesEditor.startEditingFirstProperty();
            return;
        }

        this._groupingElements[newGroupingIndex].associatedTextField.startEditing();
    }

    _handleSpreadsheetGroupingFieldDidDiscard(textField)
    {
        let groupingTextElement = textField.element;
        groupingTextElement.textContent = groupingTextElement.representedGrouping.text || "";
    }
};

WI.SpreadsheetCSSStyleDeclarationSection.Event = {
    FilterApplied: "spreadsheet-css-style-declaration-section-filter-applied",
    SelectorOrGroupingWillChange: "spreadsheet-css-style-declaration-section-selector--or-grouping-will-change",
};

WI.SpreadsheetCSSStyleDeclarationSection.MatchedSelectorElementStyleClassName = "matched";
