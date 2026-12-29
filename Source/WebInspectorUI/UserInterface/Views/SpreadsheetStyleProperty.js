/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

WI.SpreadsheetStyleProperty = class SpreadsheetStyleProperty extends WI.Object
{
    constructor(delegate, property, options = {})
    {
        super();

        console.assert(property instanceof WI.CSSProperty);

        this._delegate = delegate || null;
        this._property = property;
        this._readOnly = options.readOnly || false;
        this._hideDocumentation = !!options.hideDocumentation;
        this._element = document.createElement("div");

        if (options.selectable)
            this._element.tabIndex = -1;

        this._contentElement = null;
        this._nameElement = null;
        this._valueElement = null;
        this._cssDocumentationButton = null;
        this._jumpToEffectivePropertyButton = null;

        this._nameTextField = null;
        this._valueTextField = null;

        this._selected = false;
        this._hasInvalidVariableValue = false;
        this._cssDocumentationPopover = null;
        this._activeInlineSwatch = null;

        this.update();
        property.addEventListener(WI.CSSProperty.Event.OverriddenStatusChanged, this.updateStatus, this);
        property.addEventListener(WI.CSSProperty.Event.Changed, this.updateStatus, this);

        if (!this._readOnly) {
            property.addEventListener(WI.CSSProperty.Event.ModifiedChanged, this.updateStatus, this);

            this._element.addEventListener("blur", (event) => {
                // Keep selection after tabbing out of Web Inspector window and back.
                if (document.activeElement === this._element)
                    return;

                if (this._delegate.spreadsheetStylePropertyBlur)
                    this._delegate.spreadsheetStylePropertyBlur(event, this);
            });

            this._element.addEventListener("mouseenter", (event) => {
                if (this._delegate.spreadsheetStylePropertyMouseEnter)
                    this._delegate.spreadsheetStylePropertyMouseEnter(event, this);
            });

            new WI.KeyboardShortcut(WI.KeyboardShortcut.Modifier.CommandOrControl, WI.KeyboardShortcut.Key.Slash, () => {
                this._toggle();
                this._select();
            }, this._element);
        }
    }

    // Static

    static calculateDuplicateProperties(enabledProperties)
    {
        let duplicateProperties = new Set;
        let lastPropertyForName = new Map;
        for (let property of enabledProperties) {
            if (lastPropertyForName.has(property.name))
                duplicateProperties.add(lastPropertyForName.get(property.name));
            lastPropertyForName.set(property.name, property);
        }
        return duplicateProperties;
    }

    // Public

    get element() { return this._element; }
    get property() { return this._property; }
    get enabled() { return this._property.enabled; }

    set index(index)
    {
        this._element.dataset.propertyIndex = index;
    }

    get selected()
    {
        return this._selected;
    }

    set selected(value)
    {
        if (value === this._selected)
            return;

        this._selected = value;
        this.updateStatus();
    }

    startEditingName()
    {
        if (!this._nameTextField)
            return;

        this._nameTextField.startEditing();
    }

    startEditingValue()
    {
        if (!this._valueTextField)
            return;

        this._valueTextField.startEditing();
    }

    detached()
    {
        if (this._nameTextField?.editing)
            this._nameTextField.element.blur();
        else if (this._valueTextField?.editing)
            this._valueTextField.element.blur();

        if (this._nameTextField)
            this._nameTextField.detached();

        if (this._valueTextField)
            this._valueTextField.detached();

        this._activeInlineSwatch?.dismissPopover();
        this._activeInlineSwatch = null;

        this._cssDocumentationPopover?.dismiss();
        this._cssDocumentationPopover = null;
    }

    remove(replacement = null)
    {
        if (this._delegate && typeof this._delegate.spreadsheetStylePropertyWillRemove === "function")
            this._delegate.spreadsheetStylePropertyWillRemove(this);

        this.element.remove();

        if (replacement)
            this._property.text = replacement;
        else
            this._property.remove();

        this.detached();
    }

    update()
    {
        this.element.removeChildren();

        if (this._isEditable()) {
            this._checkboxElement = this.element.appendChild(document.createElement("input"));
            this._checkboxElement.classList.add("property-toggle");
            this._checkboxElement.type = "checkbox";
            this._checkboxElement.checked = this._property.enabled;
            this._checkboxElement.tabIndex = -1;
            this._checkboxElement.addEventListener("click", (event) => {
                event.stopPropagation();
                this._toggle();
                console.assert(this._checkboxElement.checked === this._property.enabled);
            });
        }

        this._contentElement = this.element.appendChild(document.createElement("span"));
        this._contentElement.className = "content";

        if (!this._property.enabled)
            this._contentElement.append("/* ");

        this._nameElement = this._contentElement.appendChild(document.createElement("span"));
        this._nameElement.classList.add("name");
        this._nameElement.textContent = this._property.name;

        let colonElement = this._contentElement.appendChild(document.createElement("span"));
        colonElement.classList.add("colon");
        colonElement.textContent = ": ";

        let valueContainer = this._contentElement.appendChild(document.createElement("span"));
        valueContainer.className = "value-container";

        this._valueElement = valueContainer.appendChild(document.createElement("span"));
        this._valueElement.classList.add("value");
        this._renderValue(this._property.rawValue);

        if (this._isEditable() && this._property.enabled) {
            this._nameElement.tabIndex = 0;
            this._nameElement.addEventListener("beforeinput", this._handleNameBeforeInput.bind(this));
            this._nameElement.addEventListener("paste", this._handleNamePaste.bind(this));

            this._nameTextField = new WI.SpreadsheetTextField(this, this._nameElement, this._nameCompletionDataProvider.bind(this));

            this._valueElement.tabIndex = 0;
            this._valueElement.addEventListener("beforeinput", this._handleValueBeforeInput.bind(this));

            this._valueTextField = new WI.SpreadsheetTextField(this, this._valueElement, this._valueCompletionDataProvider.bind(this));
        }

        if (this._isEditable()) {
            this._setupJumpToSymbol(this._nameElement);
            this._setupJumpToSymbol(this._valueElement);
        }

        let semicolonElement = valueContainer.appendChild(document.createElement("span"));
        semicolonElement.classList.add("semicolon");
        semicolonElement.textContent = ";";

        if (this._property.enabled) {
            this._warningElement = this.element.appendChild(document.createElement("span"));
            this._warningElement.className = "warning";
        } else
            this._contentElement.append(" */");

        this._addCSSDocumentationButton();

        if (!this._property.implicit && this._property.ownerStyle.type === WI.CSSStyleDeclaration.Type.Computed && !this._property.isShorthand) {
            let effectiveProperty = this._property.ownerStyle.nodeStyles.effectivePropertyForName(this._property.name);

            // Check if it's a user agent style BEFORE potentially replacing with shorthand.
            // User agent styles don't have styleSheetTextRange, so they get replaced below.
            let originalOwnerRule = effectiveProperty?.ownerStyle.ownerRule;
            let shouldShowGoToArrow = WI.settings.showUserAgentStyles.value || originalOwnerRule?.type !== WI.CSSStyleSheet.Type.UserAgent;

            if (effectiveProperty && !effectiveProperty.styleSheetTextRange)
                effectiveProperty = effectiveProperty.relatedShorthandProperty;

            let ownerRule = effectiveProperty?.ownerStyle.ownerRule;

            if (shouldShowGoToArrow) {
                let arrowElement = this._contentElement.appendChild(WI.createGoToArrowButton());
                arrowElement.addEventListener("click", (event) => {
                    if (!effectiveProperty || !ownerRule || !event.altKey) {
                        this._delegate.spreadsheetStylePropertyShowProperty?.(this, this._property);
                        return;
                    }

                    let sourceCode = ownerRule.sourceCodeLocation.sourceCode;
                    let {startLine, startColumn} = effectiveProperty.styleSheetTextRange;
                    WI.showSourceCodeLocation(sourceCode.createSourceCodeLocation(startLine, startColumn), {
                        ignoreNetworkTab: true,
                        ignoreSearchTab: true,
                    });
                });

                if (effectiveProperty && ownerRule)
                    arrowElement.title = WI.UIString("Option-click to show source");
            }
        }
        this.updateStatus();
    }

    updateStatus({duplicateProperties} = {})
    {
        let classNames = [WI.SpreadsheetStyleProperty.StyleClassName];
        let elementTitle = "";

        if (this._property.overridden) {
            if (!this._jumpToEffectivePropertyButton && this._delegate && this._delegate.spreadsheetStylePropertySelectByProperty && WI.settings.experimentalEnableStylesJumpToEffective.value) {
                console.assert(this._property.overridingProperty, this._property);
                if (this._property.overridingProperty) {
                    this._jumpToEffectivePropertyButton = WI.createGoToArrowButton();
                    this._jumpToEffectivePropertyButton.classList.add("select-effective-property");
                    this._jumpToEffectivePropertyButton.dataset.value = this._property.overridingProperty.rawValue;
                    this._element.append(this._jumpToEffectivePropertyButton);

                    this._jumpToEffectivePropertyButton.addEventListener("click", (event) => {
                        console.assert(this._property.overridingProperty);
                        event.stop();
                        this._delegate.spreadsheetStylePropertySelectByProperty(this._property.overridingProperty);
                    });
                }
            }

            classNames.push("overridden");

            duplicateProperties ||= WI.SpreadsheetStyleProperty.calculateDuplicateProperties(this._property.ownerStyle.enabledProperties);
            if (duplicateProperties.has(this._property)) {
                classNames.push("has-warning");
                elementTitle = WI.UIString("Duplicate property");
            }
        }

        if (this._property.implicit)
            classNames.push("implicit");

        if (this._property.ownerStyle.inherited && !this._property.inherited)
            classNames.push("not-inherited");

        if (!this._property.valid && this._property.hasOtherVendorNameOrKeyword())
            classNames.push("other-vendor");
        else if (this._hasInvalidVariableValue || (!this._property.valid && this._property.value !== "")) {
            classNames.push("has-warning");

            if (!WI.cssManager.propertyNameCompletions?.isValidPropertyName(this._property.name)) {
                classNames.push("invalid-name");
                elementTitle = WI.UIString("Unsupported property name");
            } else {
                classNames.push("invalid-value");
                elementTitle = WI.UIString("Unsupported property value");
            }
        } else if (this._property.name === "flow-tolerance") {
            classNames.push("has-warning", "deprecated-name");
            elementTitle = WI.UIString("\u0022%s\u0022 is deprecated. Use \u0022%s\u0022 instead.").format("flow-tolerance", "fit-tolerance");
        }

        if (!this._property.enabled)
            classNames.push("disabled");

        if (this._property.modified && this._property.name && this._property.rawValue)
            classNames.push("modified");

        if (this._selected)
            classNames.push("selected");

        if (this._valueTextField && this._valueTextField.value.includes("\n"))
            classNames.push("has-newline");

        this._element.className = classNames.join(" ");
        this._element.title = elementTitle;
    }

    applyFilter(filterText)
    {
        let lowerCaseFilterText = filterText.toLowerCase();

        let matchesName = this._nameElement.textContent.toLowerCase().includes(lowerCaseFilterText);
        this._nameElement.classList.toggle(WI.GeneralStyleDetailsSidebarPanel.FilterMatchSectionClassName, !!matchesName);

        let matchesValue = this._valueElement.textContent.toLowerCase().includes(lowerCaseFilterText);
        this._valueElement.classList.toggle(WI.GeneralStyleDetailsSidebarPanel.FilterMatchSectionClassName, !!matchesValue);

        let matches = matchesName || matchesValue;
        this._contentElement.classList.toggle(WI.GeneralStyleDetailsSidebarPanel.NoFilterMatchInPropertyClassName, !matches);
        return matches;
    }

    additionalFunctionValueCompletionsProvider(functionName)
    {
        switch (functionName) {
        case "var":
            return Array.from(this._property.ownerStyle.nodeStyles.allCSSVariables);

        case "attr":
            return this._property.ownerStyle.node.attributes().map((attribute) => attribute.name);
        }

        return [];
    }

    // SpreadsheetTextField delegate

    spreadsheetTextFieldWillStartEditing(textField)
    {
        let isEditingName = textField === this._nameTextField;
        textField.value = isEditingName ? this._property.name : this._property.rawValue;
    }

    spreadsheetTextFieldInitialCompletionIndex(textField, completions)
    {
        if (textField === this._nameTextField && WI.settings.experimentalCSSSortPropertyNameAutocompletionByUsage.value)
            return WI.CSSProperty.indexOfCompletionForMostUsedPropertyName(completions);
        return 0;
    }

    spreadsheetTextFieldAllowsNewlines(textField)
    {
        return textField === this._valueTextField;
    }

    spreadsheetTextFieldDidChange(textField)
    {
        if (textField === this._valueTextField)
            this._handleValueChange();
        else if (textField === this._nameTextField)
            this._handleNameChange();
    }

    spreadsheetTextFieldDidCommit(textField, {direction})
    {
        let isEditingName = textField === this._nameTextField;
        let willMoveToName = direction === "backward" && !isEditingName;
        let willMoveToValue = direction === "forward" && isEditingName && !!this._property.name;
        let willRemoveProperty = !willMoveToName && !willMoveToValue && (!this._property.name || !this._property.rawValue);

        this._addCSSDocumentationButton();

        if (!isEditingName && !willRemoveProperty)
            this._renderValue(this._property.rawValue);

        this._cssDocumentationPopover?.dismiss();
        this._cssDocumentationPopover = null;

        if (willMoveToValue) {
            this._markUndoableStateIfEditingExistingProperty();
            // Move focus from the name to the value.
            this._valueTextField.startEditing();
            return;
        }

        if (willMoveToName) {
            this._markUndoableStateIfEditingExistingProperty();
            // Move focus from the value to the name.
            this._nameTextField.startEditing();
            return;
        }

        if (willRemoveProperty) {
            if (typeof this._delegate.spreadsheetStylePropertyFocusMoved === "function")
                this._delegate.spreadsheetStylePropertyFocusMoved(this, {direction, willRemoveProperty});

            this._removeAndMarkUndoableState();
            return;
        }

        this._property.isNewProperty = false;
        this._markUndoableState();

        if (typeof this._delegate.spreadsheetStylePropertyFocusMoved === "function") {
            // Move focus away from the current property, to the next or previous one, if exists, or to the next or previous rule, if exists.
            this._delegate.spreadsheetStylePropertyFocusMoved(this, {direction, willRemoveProperty});
        }
    }

    spreadsheetTextFieldDidBlur(textField, event)
    {
        this._addCSSDocumentationButton();

        let focusedOutsideThisProperty = event.relatedTarget !== this._nameElement && event.relatedTarget !== this._valueElement;
        if (focusedOutsideThisProperty) {
            if (!this._nameTextField.value.trim() || !this._valueTextField.value.trim()) {
                this._removeAndMarkUndoableState();
                return;
            }

            this._property.isNewProperty = false;
        }

        if (textField === this._valueTextField)
            this._renderValue(this._property.rawValue);

        if (typeof this._delegate.spreadsheetStylePropertyFocusMoved === "function")
            this._delegate.spreadsheetStylePropertyFocusMoved(this, {direction: null});

        if (focusedOutsideThisProperty)
            this._markUndoableState();
        else
            this._markUndoableStateIfEditingExistingProperty();
    }

    spreadsheetTextFieldDidBackspace(textField)
    {
        if (textField === this._nameTextField)
            this.spreadsheetTextFieldDidCommit(textField, {direction: "backward"});
        else if (textField === this._valueTextField)
            this._nameTextField.startEditing();
    }

    spreadsheetTextFieldDidPressEsc(textField, textBeforeEditing)
    {
        let isNewProperty = !textBeforeEditing;
        if (isNewProperty) {
            this._removeAndMarkUndoableState();
            return;
        }

        this._markUndoableState();

        if (this._delegate.spreadsheetStylePropertyDidPressEsc)
            this._delegate.spreadsheetStylePropertyDidPressEsc(this);
    }

    // Popover delegate

    willDismissPopover()
    {
        this._cssDocumentationPopover = null;
    }

    // InlineSwatch delegate

    inlineSwatchWillDeactivate(inlineSwatch)
    {
        if (this._activeInlineSwatch !== inlineSwatch)
            return;

        this._activeInlineSwatch = null;
        this._markUndoableState();
    }

    inlineSwatchGetColorVariables(inlineSwatch)
    {
        return this._property.ownerStyle.nodeStyles.computedStyle.variablesForType(WI.CSSStyleDeclaration.VariablesGroupType.Colors);
    }

    inlineSwatchGetContrastInfo(inlineSwatch)
    {
        let propertyName = this._property.name.toLowerCase();
        let isTextColorProperty = propertyName === "color" || propertyName === "-webkit-text-fill-color" || propertyName === "-webkit-text-stroke-color";
        let isBackgroundColor = propertyName === "background-color" || propertyName === "background";

        if (!isTextColorProperty && !isBackgroundColor)
            return null;

        let computedStyle = this._property.ownerStyle.nodeStyles?.computedStyle;
        if (!computedStyle)
            return null;

        let contrastPropertyName = isTextColorProperty ? "background-color" : "color";
        let contrastColor = WI.Color.fromString(computedStyle.propertyForName(contrastPropertyName)?.value ?? "");
        if (!contrastColor)
            return null;

        if (contrastColor.alpha < 1)
            contrastColor = contrastColor.blendOverBackground(WI.Color.fromString("white"));

        let fontSizeInPt = parseFloat(computedStyle.propertyForName("font-size")?.value) * 0.75;
        let isLargeText = fontSizeInPt >= 18;
        if (!isLargeText && fontSizeInPt >= 14) {
            let fontWeight = parseInt(computedStyle.propertyForName("font-weight")?.value);
            isLargeText = fontWeight >= 700;
        }

        return {contrastColor, isLargeText, isBackgroundColor};
    }

    // Private

    _toggle()
    {
        this._property.commentOut(this.property.enabled);
        this._markUndoableState();
        this.update();
    }

    _markUndoableState()
    {
        this._property.ownerStyle?.markUndoableState();
    }

    _markUndoableStateIfEditingExistingProperty()
    {
        if (!this._property.isNewProperty && this._property.name && this._property.rawValue)
            this._markUndoableState();
    }

    _removeAndMarkUndoableState(replacement = null)
    {
        this.remove(replacement);
        this._markUndoableState();
    }

    _select()
    {
        if (this._delegate && this._delegate.spreadsheetStylePropertySelect) {
            let index = parseInt(this._element.dataset.propertyIndex);
            this._delegate.spreadsheetStylePropertySelect(index);
        }
    }

    _isEditable()
    {
        return !this._readOnly && this._property.editable;
    }

    _renderValue(value)
    {
        this._hasInvalidVariableValue = false;
        this._activeInlineSwatch = null;

        const maxValueLength = 150;
        let tokens = WI.tokenizeCSSValue(value);

        if (this._property.enabled && !this._property.overridden && this._property.valid && !this._property.hasOtherVendorNameOrKeyword())
            tokens = this._replaceSpecialTokens(tokens);

        tokens = tokens.map((token) => {
            if (token instanceof Element)
                return token;

            let className = "";

            if (token.type) {
                if (token.type.includes("string"))
                    className = "token-string";
                else if (token.type.includes("link"))
                    className = "token-link";
                else if (token.type.includes("comment"))
                    className = "token-comment";
            }

            if (className) {
                let span = document.createElement("span");
                span.classList.add(className);
                span.textContent = token.value.truncateMiddle(maxValueLength);

                if (token.type && token.type.includes("link"))
                    span.addEventListener("contextmenu", this._handleLinkContextMenu.bind(this, token));

                return span;
            }

            return token.value;
        });

        this._valueElement.removeChildren();
        this._valueElement.append(...tokens);
    }

    _addCSSDocumentationButton()
    {
        if (this._hideDocumentation)
            return;

        if (this._cssDocumentationButton) {
            this._cssDocumentationButton.remove();
            this._cssDocumentationButton = null;
        }

        if (this.property.isVariable)
            return;

        if (!WI.cssManager.propertyNameCompletions?.isValidPropertyName(this._property.name))
            return;

        if (!CSSDocumentation.hasOwnProperty(this._property.name) && !CSSDocumentation.hasOwnProperty(this._property.canonicalName))
            return;

        this._cssDocumentationButton = this._contentElement.appendChild(document.createElement("button"));
        this._cssDocumentationButton.className = "css-documentation-button";
        this._cssDocumentationButton.title = WI.UIString("Click to show documentation", "Click to show documentation @ CSS Documentation Button", "Tooltip to show purpose of the CSS documentation button");
        this._cssDocumentationButton.addEventListener("mousedown", this._handleCSSDocumentationButtonClicked.bind(this));
    }

    _handleCSSDocumentationButtonClicked(event)
    {
        if (event.button !== 0)
            return;

        if (this._valueTextField?.editing) {
            event.stopPropagation();
            event.preventDefault();
            this._valueTextField.discardCompletion();
        }

        this._presentCSSDocumentation();
    }

    _presentCSSDocumentation()
    {
        this._cssDocumentationPopover ??= new WI.CSSDocumentationPopover(this._property, this);
        this._cssDocumentationPopover.show(this._nameElement);
    }

    _createInlineSwatch(type, contents, valueObject)
    {
        let tokenElement = document.createElement("span");
        let innerElement = document.createElement("span");
        for (let item of contents) {
            if (item instanceof Node)
                innerElement.appendChild(item);
            else if (typeof item === "object")
                innerElement.append(item.value);
            else
                innerElement.append(item);
        }

        let variableType = null;
        if (type === WI.InlineSwatch.Type.Variable) {
            const variableNameStart = 4;
            const varibleNameEnd = 1;
            let computedColorCSSVariables = this.property.ownerStyle.nodeStyles.computedStyle.variablesForType(WI.CSSStyleDeclaration.VariablesGroupType.Colors);
            let valueString = valueObject.toString();
            for (let variable of computedColorCSSVariables) {
                let index = valueString.indexOf(variable.name);
                let match = (!index && variable.name.length === valueString.length)
                         || (index === variableNameStart && variableNameStart + variable.name.length === valueString.length - varibleNameEnd);
                if (match) {
                    variableType = WI.InlineSwatch.Type.Color;
                    break;
                }
            }
            if (!variableType) {
                valueObject = () => {
                    return this._property.ownerStyle.nodeStyles.computedStyle.resolveVariableValue(innerElement.textContent);
                };
            }
        }

        let swatch = new WI.InlineSwatch(type, valueObject, {readOnly: !this._isEditable(), variableType, delegate: this});

        swatch.addEventListener(WI.InlineSwatch.Event.ValueChanged, function(event) {
            let value = event.data.value && event.data.value.toString();
            if (!value)
                return;

            innerElement.textContent = value;
            this._handleValueChange();

            if (this._activeInlineSwatch !== swatch)
                this._markUndoableState();
        }, this);

        swatch.addEventListener(WI.InlineSwatch.Event.Activated, function(event) {
            this._activeInlineSwatch = swatch;
            this._delegate?.stylePropertyInlineSwatchActivated?.();
        }, this);

        if (this._delegate && typeof this._delegate.stylePropertyInlineSwatchDeactivated === "function") {
            swatch.addEventListener(WI.InlineSwatch.Event.Deactivated, function(event) {
                this._delegate.stylePropertyInlineSwatchDeactivated();
            }, this);
        }

        tokenElement.append(swatch.element, innerElement);

        return tokenElement;
    }

    _replaceSpecialTokens(tokens)
    {
        // FIXME: <https://webkit.org/b/178636> Web Inspector: Styles: Make inline widgets work with CSS functions (var(), calc(), etc.)
        // FIXME: <https://webkit.org/b/233055> Web Inspector: Add a swatch for justify-content, justify-items, and justify-self

        if (this._property.name === "box-shadow")
            return this._addDashedFunctionTokens(this._addBoxShadowTokens(tokens));

        if (WI.AlignmentData.isAlignmentAwarePropertyName(this._property.name))
            return this._addDashedFunctionTokens(this._addAlignmentTokens(tokens, this._property.name));

        if (this._property.isVariable || WI.CSSKeywordCompletions.isColorAwareProperty(this._property.name)) {
            tokens = this._addGradientTokens(tokens);
            tokens = this._addColorTokens(tokens);
        }

        if (this._property.isVariable || WI.CSSKeywordCompletions.isEasingAwareProperty(this._property.name)) {
            tokens = this._addTimingFunctionTokens(tokens, "cubic-bezier");
            tokens = this._addTimingFunctionTokens(tokens, "linear");
            tokens = this._addTimingFunctionTokens(tokens, "spring");
            tokens = this._addTimingFunctionTokens(tokens, "steps");
        }

        tokens = this._addVariableTokens(tokens);
        tokens = this._addDashedFunctionTokens(tokens);

        return tokens;
    }

    // The calls of the @function rules that the Styles sidebar shows have a button after them to show the function.
    _addDashedFunctionTokens(tokens)
    {
        let nodeStyles = this._property.ownerStyle.nodeStyles;
        if (!nodeStyles?.functionRules.length || this._property.ownerStyle.type === WI.CSSStyleDeclaration.Type.Computed || !this._delegate?.spreadsheetStylePropertyShowFunction)
            return tokens;

        let isToken = (token) => !(token instanceof Node) && typeof token.value === "string";
        let newTokens = [];
        let pendingCalls = [];
        for (let i = 0; i < tokens.length; ++i) {
            let token = tokens[i];
            newTokens.push(token);
            if (!isToken(token))
                continue;

            let nextToken = tokens[i + 1];
            if (WI.CSSProperty.isVariable(token.value) && nextToken && isToken(nextToken) && nextToken.value === "(") {
                pendingCalls.push({name: token.value, depth: 0});
                continue;
            }

            let call = pendingCalls.at(-1);
            if (!call)
                continue;

            if (token.value === "(")
                ++call.depth;
            else if (token.value === ")" && !--call.depth) {
                pendingCalls.pop();
                if (!nodeStyles.callsFunction(call.name))
                    continue;

                let arrowElement = WI.createGoToArrowButton();
                arrowElement.classList.add("show-function");
                arrowElement.title = WI.UIString("Go to function");
                arrowElement.addEventListener("click", (event) => {
                    event.stop();
                    this._delegate.spreadsheetStylePropertyShowFunction(this, call.name);
                });
                newTokens.push(arrowElement);
            }
        }
        return newTokens;
    }

    _addGradientTokens(tokens)
    {
        let gradientRegex = /^(repeating-)?(linear|radial|conic)-gradient$/i;
        let newTokens = [];
        let gradientStartIndex = NaN;
        let openParenthesis = 0;

        for (let i = 0; i < tokens.length; i++) {
            let token = tokens[i];
            if (token.type && /\bvariable\b/.test(token.type) && /\bcallee\b/.test(token.type) && gradientRegex.test(token.value)) {
                gradientStartIndex = i;
                openParenthesis = 0;
            } else if (token.value === "(" && !isNaN(gradientStartIndex))
                openParenthesis++;
            else if (token.value === ")" && !isNaN(gradientStartIndex)) {
                openParenthesis--;
                if (openParenthesis > 0) {
                    // Matched a CSS function inside of the gradient.
                    continue;
                }

                let rawTokens = tokens.slice(gradientStartIndex, i + 1);

                let text = this._resolveVariables(rawTokens.map((token) => token.value).join(""));
                rawTokens = this._addVariableTokens(rawTokens);

                let gradient = WI.Gradient.fromString(text);
                if (gradient)
                    newTokens.push(this._createInlineSwatch(WI.InlineSwatch.Type.Gradient, rawTokens, gradient));
                else
                    newTokens.pushAll(rawTokens);

                gradientStartIndex = NaN;
            } else if (isNaN(gradientStartIndex))
                newTokens.push(token);
        }

        return newTokens;
    }

    _addColorTokens(tokens)
    {
        let newTokens = [];
        let openParentheses = 0;

        let pushPossibleColorToken = (text, ...rawTokens) => {
            let color = WI.Color.fromString(text);
            if (color)
                newTokens.push(this._createInlineSwatch(WI.InlineSwatch.Type.Color, rawTokens, color));
            else
                newTokens.pushAll(rawTokens);
        };

        let colorFunctionStartIndex = NaN;

        for (let i = 0; i < tokens.length; i++) {
            let token = tokens[i];
            if (token.type && /\bhex-color\b/.test(token.type)) {
                // Hex
                pushPossibleColorToken(token.value, token);
            } else if (isNaN(colorFunctionStartIndex)
                && WI.Color.FunctionNames.has(token.value)
                && tokens[i + 1]?.value === "("
                && token.type
                && ((/\bvariable\b/.test(token.type) && /\bcallee\b/.test(token.type)) || /\bkeyword\b/.test(token.type))) {
                // Color Function start
                colorFunctionStartIndex = i;
            } else if (isNaN(colorFunctionStartIndex)
                && tokens[i + 1]?.value !== "("
                && token.type
                && (/\batom\b/.test(token.type) || /\bkeyword\b/.test(token.type))) {
                // Color keyword
                pushPossibleColorToken(token.value, token);
            } else if (!isNaN(colorFunctionStartIndex)) {
                if (token.value === "(") {
                    ++openParentheses;
                    continue;
                }

                if (token.value !== ")")
                    continue;

                if (--openParentheses)
                    continue;

                // A function will always have a `(` after the function name.
                let functionOpeningTokens = tokens.slice(colorFunctionStartIndex, colorFunctionStartIndex + 2);

                // Functions may contain additional functions that can be represented by a color swatch. (e.g. `color-mix`)
                let functionInnerTokens = tokens.slice(colorFunctionStartIndex + 2, i);
                functionInnerTokens = this._addColorTokens(functionInnerTokens);

                let functionClosingToken = tokens[i];

                let functionTokens = [...functionOpeningTokens, ...functionInnerTokens, functionClosingToken];

                let text = this._resolveVariables(functionTokens.map((token) => token.value).join(""));
                functionTokens = this._addVariableTokens(functionTokens);

                pushPossibleColorToken(text, ...functionTokens);
                colorFunctionStartIndex = NaN;
            } else
                newTokens.push(token);
        }

        return newTokens;
    }

    _addTimingFunctionTokens(tokens, tokenType)
    {
        if (!this._isEditable())
            return tokens;

        let newTokens = [];
        let startIndex = NaN;
        let openParenthesis = 0;

        for (let i = 0; i < tokens.length; i++) {
            let token = tokens[i];

            if (tokens[i + 1]?.value !== "(") {
                if (token.value in WI.CubicBezierTimingFunction.keywordValues) {
                    newTokens.push(this._createInlineSwatch(WI.InlineSwatch.Type.CubicBezierTimingFunction, [token], WI.CubicBezierTimingFunction.fromString(token.value)));
                    continue;
                }

                if (token.value in WI.LinearTimingFunction.keywordValues) {
                    newTokens.push(this._createInlineSwatch(WI.InlineSwatch.Type.LinearTimingFunction, [token], WI.LinearTimingFunction.fromString(token.value)));
                    continue;
                }

                if (token.value in WI.StepsTimingFunction.keywordValues) {
                    newTokens.push(this._createInlineSwatch(WI.InlineSwatch.Type.StepsTimingFunction, [token], WI.StepsTimingFunction.fromString(token.value)));
                    continue;
                }
            }

            if (token.value === tokenType && token.type && /\bvariable\b/.test(token.type) && /\bcallee\b/.test(token.type)) {
                startIndex = i;
                openParenthesis = 0;
                continue;
            }

            if (!isNaN(startIndex)) {
                switch (token.value) {
                case "(":
                    ++openParenthesis;
                    break;

                case ")":
                    if (!--openParenthesis) {
                        let rawTokens = tokens.slice(startIndex, i + 1);

                        let text = this._resolveVariables(rawTokens.map((token) => token.value).join(""));
                        rawTokens = this._addVariableTokens(rawTokens);

                        let valueObject = null;
                        let inlineSwatchType;
                        switch (tokenType) {
                        case "cubic-bezier":
                            valueObject = WI.CubicBezierTimingFunction.fromString(text);
                            inlineSwatchType = WI.InlineSwatch.Type.CubicBezierTimingFunction;
                            break;

                        case "linear":
                            valueObject = WI.LinearTimingFunction.fromString(text);
                            inlineSwatchType = WI.InlineSwatch.Type.LinearTimingFunction;
                            break;

                        case "spring":
                            valueObject = WI.SpringTimingFunction.fromString(text);
                            inlineSwatchType = WI.InlineSwatch.Type.SpringTimingFunction;
                            break;

                        case "steps":
                            valueObject = WI.StepsTimingFunction.fromString(text);
                            inlineSwatchType = WI.InlineSwatch.Type.StepsTimingFunction;
                            break;
                        }

                        if (valueObject)
                            newTokens.push(this._createInlineSwatch(inlineSwatchType, rawTokens, valueObject));
                        else
                            newTokens.pushAll(rawTokens);

                        startIndex = NaN;
                    }
                    break;
                }

                continue;
            }

            newTokens.push(token);
        }

        return newTokens;
    }

    _addBoxShadowTokens(tokens)
    {
        if (!this._isEditable())
            return tokens;

        let newTokens = [];
        let startIndex = 0;
        let openParentheses = 0;

        for (let i = 0; i <= tokens.length; i++) {
            let token = tokens[i];
            if (i === tokens.length || (token.value === "," && !openParentheses)) {
                let rawTokens = tokens.slice(startIndex, i);

                let firstNonWhitespaceIndex = Infinity;
                let lastNonWhitespaceIndex = 0;
                for (let j = 0; j < rawTokens.length; ++j) {
                    if (/\s/.test(rawTokens[j].value))
                        continue;

                    firstNonWhitespaceIndex = Math.min(firstNonWhitespaceIndex, j);
                    lastNonWhitespaceIndex = Math.max(lastNonWhitespaceIndex, j);
                }

                let nonWhitespaceTokens = rawTokens.slice(firstNonWhitespaceIndex, lastNonWhitespaceIndex + 1);

                newTokens.pushAll(rawTokens.slice(0, firstNonWhitespaceIndex));

                let text = this._resolveVariables(nonWhitespaceTokens.map((rawToken) => rawToken.value).join(""));
                nonWhitespaceTokens = this._addVariableTokens(nonWhitespaceTokens);

                let boxShadow = WI.BoxShadow.fromString(text);
                if (boxShadow)
                    newTokens.push(this._createInlineSwatch(WI.InlineSwatch.Type.BoxShadow, nonWhitespaceTokens, boxShadow));
                else
                    newTokens.pushAll(nonWhitespaceTokens);

                newTokens.pushAll(rawTokens.slice(lastNonWhitespaceIndex + 1));

                if (token)
                    newTokens.push(token);

                startIndex = i + 1;
                continue;
            }

            if (token.value === "(") {
                ++openParentheses;
                continue;
            }

            if (token.value === ")") {
                --openParentheses;
                continue;
            }
        }

        return newTokens;
    }

    _addAlignmentTokens(tokens, propertyName)
    {
        // FIXME: <https://webkit.org/b/233281> Web Inspector: Alignment swatch should handle multi-token values better
        let text = this._resolveVariables(tokens.map((token) => token.value).join(""));
        let swatch = this._createInlineSwatch(WI.InlineSwatch.Type.Alignment, this._addVariableTokens(tokens), new WI.AlignmentData(propertyName, text));
        return [swatch];
    }

    _addVariableTokens(tokens)
    {
        let newTokens = [];
        let startIndex = NaN;
        let openParenthesis = 0;

        for (let i = 0; i < tokens.length; i++) {
            let token = tokens[i];
            if (token.value === "var" && token.type && /\bvariable\b/.test(token.type) && /\bcallee\b/.test(token.type)) {
                if (isNaN(startIndex)) {
                    startIndex = i;
                    openParenthesis = 0;
                }
            } else if (token.value === "(" && !isNaN(startIndex))
                ++openParenthesis;
            else if (token.value === ")" && !isNaN(startIndex)) {
                --openParenthesis;
                if (openParenthesis > 0)
                    continue;

                let rawTokens = tokens.slice(startIndex, i + 1);
                let variableNameIndex = rawTokens.findIndex((token) => WI.CSSProperty.isVariable(token.value) && /\bvariable-2\b/.test(token.type));
                if (variableNameIndex !== -1) {
                    let contents = rawTokens.slice(0, variableNameIndex + 1);

                    // The variables of a function body are its parameters and its local variables, not the ones of the node.
                    let isInFunctionBody = !!WI.DOMNodeStyles.functionNameOfRule(this._property.ownerStyle.ownerRule);
                    if (WI.settings.experimentalEnableStylesJumpToVariableDeclaration.value && this._property.ownerStyle.type !== WI.CSSStyleDeclaration.Type.Computed && !isInFunctionBody && this._delegate && this._delegate.spreadsheetStylePropertySelectByProperty) {
                        let effectiveVariableProperty = this._property.ownerStyle.nodeStyles.effectivePropertyForName(rawTokens[variableNameIndex].value);
                        if (effectiveVariableProperty) {
                            let arrowElement = WI.createGoToArrowButton();
                            arrowElement.classList.add("select-variable-property");
                            arrowElement.title = WI.UIString("Go to variable");
                            arrowElement.addEventListener("click", (event) => {
                                event.stop();
                                this._delegate.spreadsheetStylePropertySelectByProperty(effectiveVariableProperty);
                            });
                            contents.push(arrowElement);
                        }
                    }

                    let fallbackStartIndex = rawTokens.findIndex((value, i) => i > variableNameIndex + 1 && /\bm-css\b/.test(value.type));
                    if (fallbackStartIndex !== -1) {
                        contents.pushAll(rawTokens.slice(variableNameIndex + 1, fallbackStartIndex));

                        let fallbackTokens = rawTokens.slice(fallbackStartIndex);
                        fallbackTokens = this._addBoxShadowTokens(fallbackTokens);
                        fallbackTokens = this._addGradientTokens(fallbackTokens);
                        fallbackTokens = this._addColorTokens(fallbackTokens);
                        fallbackTokens = this._addTimingFunctionTokens(fallbackTokens, "cubic-bezier");
                        fallbackTokens = this._addTimingFunctionTokens(fallbackTokens, "linear");
                        fallbackTokens = this._addTimingFunctionTokens(fallbackTokens, "spring");
                        fallbackTokens = this._addTimingFunctionTokens(fallbackTokens, "steps");
                        fallbackTokens = this._addVariableTokens(fallbackTokens);
                        contents.pushAll(fallbackTokens);
                    } else
                        contents.pushAll(rawTokens.slice(variableNameIndex + 1));

                    let text = rawTokens.reduce((accumulator, token) => accumulator + token.value, "");
                    if (this._property.ownerStyle.nodeStyles.computedStyle.resolveVariableValue(text))
                        newTokens.push(this._createInlineSwatch(WI.InlineSwatch.Type.Variable, contents, text));
                    else
                        newTokens.pushAll(contents);
                } else {
                    this._hasInvalidVariableValue = true;
                    newTokens.pushAll(rawTokens);
                }

                startIndex = NaN;
            } else if (isNaN(startIndex))
                newTokens.push(token);
        }

        return newTokens;
    }

    _resolveVariables(cssText)
    {
        return cssText.replace(/var\(--[^)]+\)/g, (match) => this._property.ownerStyle.nodeStyles.computedStyle.resolveVariableValue(match) || match);
    }

    _handleNameChange()
    {
        this._property.name = this._nameTextField.value;
    }

    _handleValueChange()
    {
        let value = this._valueTextField.value;

        this._property.rawValue = value.trim();

        this._element.classList.toggle("has-newline", value.includes("\n"));
    }

    _handleNameBeforeInput(event)
    {
        if (event.data !== ":" || event.inputType !== "insertText")
            return;

        event.preventDefault();
        this._nameTextField.discardCompletion();
        this._valueTextField.startEditing();
    }

    _handleNamePaste(event)
    {
        let text = event.clipboardData.getData("text/plain");
        if (!text || !text.includes(":"))
            return;

        event.preventDefault();

        this._nameTextField.stopEditing();
        this._removeAndMarkUndoableState(text);

        if (this._delegate.spreadsheetStylePropertyAddBlankPropertySoon) {
            this._delegate.spreadsheetStylePropertyAddBlankPropertySoon(this, {
                index: parseInt(this._element.dataset.propertyIndex) + 1,
            });
        }
    }

    _nameCompletionDataProvider(text, options = {})
    {
        return WI.CSSKeywordCompletions.forPartialPropertyName(text, options);
    }

    _handleValueBeforeInput(event)
    {
        if (event.data !== ";" || event.inputType !== "insertText")
            return;

        let text = this._valueTextField.valueWithoutSuggestion();
        let selection = window.getSelection();
        if (!selection.rangeCount || selection.getRangeAt(0).endOffset !== text.length)
            return;

        let unbalancedCharacters = WI.CSSCompletions.completeUnbalancedValue(text);
        if (unbalancedCharacters)
            return;

        event.preventDefault();
        this._valueTextField.stopEditing();
        this.spreadsheetTextFieldDidCommit(this._valueTextField, {direction: "forward"});
    }

    _valueCompletionDataProvider(text, options = {})
    {
        options.additionalFunctionValueCompletionsProvider = this.additionalFunctionValueCompletionsProvider.bind(this);
        return WI.CSSKeywordCompletions.forPartialPropertyValue(text, this._nameElement.textContent.trim(), options);
    }

    _setupJumpToSymbol(element)
    {
        element.addEventListener("mousedown", (event) => {
            if (event.button !== 0)
                return;

            if (!WI.modifierKeys.metaKey)
                return;

            if (element.isContentEditable)
                return;

            let sourceCodeLocation = null;
            if (this._property.ownerStyle.ownerRule)
                sourceCodeLocation = this._property.ownerStyle.ownerRule.sourceCodeLocation;

            if (!sourceCodeLocation)
                return;

            let range = this._property.styleSheetTextRange;
            const options = {
                ignoreNetworkTab: true,
                ignoreSearchTab: true,
                initiatorHint: WI.TabBrowser.TabNavigationInitiator.LinkClick,
            };
            let sourceCode = sourceCodeLocation.sourceCode;
            WI.showSourceCodeLocation(sourceCode.createSourceCodeLocation(range.startLine, range.startColumn), options);
        });
    }

    _handleLinkContextMenu(token, event)
    {
        let contextMenu = WI.ContextMenu.createFromEvent(event);

        let resolveURL = (url) => {
            let ownerStyle = this._property.ownerStyle;
            if (!ownerStyle)
                return url;

            let ownerStyleSheet = ownerStyle.ownerStyleSheet;
            if (!ownerStyleSheet) {
                let ownerRule = ownerStyle.ownerRule;
                if (ownerRule)
                    ownerStyleSheet = ownerRule.ownerStyleSheet;
            }

            let node = ownerStyle.node;
            if (!node) {
                let nodeStyles = ownerStyle.nodeStyles;
                if (!nodeStyles) {
                    let ownerRule = ownerStyle.ownerRule;
                    if (ownerRule)
                        nodeStyles = ownerRule.nodeStyles;
                }
                if (nodeStyles)
                    node = nodeStyles.node;
            }

            let baseURL = ownerStyleSheet?.baseURLForNode(node);
            if (baseURL)
                return absoluteURL(url, baseURL);

            if (node) {
                let ownerDocument = node.ownerDocument;
                if (ownerDocument)
                    return absoluteURL(url, node.ownerDocument.documentURL);
            }

            return url;
        };

        WI.appendContextMenuItemsForURL(contextMenu, resolveURL(token.value));
    }
};

WI.SpreadsheetStyleProperty.StyleClassName = "property";
