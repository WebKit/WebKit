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

// The @function rules that the styles of the node call, pinned to the bottom of the Styles sidebar.
WI.SpreadsheetCSSFunctionsGroup = class SpreadsheetCSSFunctionsGroup extends WI.View
{
    constructor(delegate)
    {
        super();

        this._delegate = delegate || null;

        this.element.classList.add("spreadsheet-css-functions-group");
        this.element.hidden = true;

        this._collapsedSetting = new WI.Setting("style-rules-functions-group-collapsed", true);
        // The maximum height that the group was resized to, if any.
        this._maximumHeightSetting = new WI.Setting("style-rules-functions-group-maximum-height", 0);

        this._resizer = new WI.Resizer(WI.Resizer.RuleOrientation.Horizontal, this);
        this.element.appendChild(this._resizer.element);

        this._headerElement = this.element.appendChild(document.createElement("div"));
        this._headerElement.className = "header";
        this._headerElement.tabIndex = 0;
        this._headerElement.setAttribute("role", "button");
        this._headerElement.addEventListener("click", this._handleHeaderClick.bind(this));
        this._headerElement.addEventListener("keydown", this._handleHeaderKeyDown.bind(this));

        let titleElement = this._headerElement.appendChild(document.createElement("span"));
        titleElement.className = "title";
        titleElement.textContent = WI.UIString("Functions", "Functions @ Styles details sidebar panel", "Title of the group of the CSS functions that the styles of the selected element call");

        this._countElement = this._headerElement.appendChild(document.createElement("span"));
        this._countElement.className = "count";

        // Like the other sections, the ones of the functions are left to right.
        this._sectionsElement = this.element.appendChild(document.createElement("div"));
        this._sectionsElement.className = "sections";
        this._sectionsElement.dir = "ltr";

        this._nodeStyles = null;
        this._sections = [];
        this._sectionForStyle = new WeakMap;
        this._shouldRefreshSections = true;

        this._updateCollapsed();
    }

    // Public

    get nodeStyles() { return this._nodeStyles; }

    set nodeStyles(nodeStyles)
    {
        if (this._nodeStyles === nodeStyles)
            return;

        this._nodeStyles?.removeEventListener(WI.DOMNodeStyles.Event.Refreshed, this._handleNodeStylesRefreshed, this);
        this._nodeStyles = nodeStyles || null;
        this._nodeStyles?.addEventListener(WI.DOMNodeStyles.Event.Refreshed, this._handleNodeStylesRefreshed, this);

        this._shouldRefreshSections = true;
        this.needsLayout();
    }

    get collapsed()
    {
        return this._collapsedSetting.value;
    }

    set collapsed(collapsed)
    {
        if (this.collapsed === collapsed)
            return;

        this._collapsedSetting.value = collapsed;
        this._updateCollapsed();
    }

    get hasLockedStyle()
    {
        return this._sections.some((section) => section.hasLockedStyle);
    }

    // Expands the group to show the @function rule with the name, and highlights it. Functions with the same name in different
    // tree scopes are revealed by their first rule.
    revealFunction(name)
    {
        this.collapsed = false;
        this.updateLayout();

        // Like for a variable, the first declaration of the function is selected.
        let section = this._sections.find((section) => WI.DOMNodeStyles.functionNameOfRule(section.style.ownerRule) === name);
        if (!section)
            return;

        for (let otherSection of this._sections)
            otherSection.deselectProperties();

        let property = section.style.visibleProperties[0];
        if (property)
            section.highlightProperty(property);
        else
            section.element.scrollIntoView({block: "nearest"});
    }

    // Resizer delegate

    resizerDragStarted(resizer)
    {
        this._heightBeforeResize = this._sectionsElement.offsetHeight;
    }

    resizerDragging(resizer, positionDelta)
    {
        // Resizing the group sets how tall it can be, so that it is never taller than its functions.
        this._setMaximumHeight(Math.max(WI.SpreadsheetCSSFunctionsGroup.MinimumHeight, this._heightBeforeResize + positionDelta));
    }

    resizerDragEnded(resizer)
    {
        this._maximumHeightSetting.value = parseFloat(this._sectionsElement.style.maxHeight) || 0;
    }

    // SpreadsheetCSSStyleDeclarationSection delegate

    spreadsheetCSSStyleDeclarationSectionSelectProperty(property)
    {
        // The declarations that are selected from the functions, like the effective ones, are in the rules.
        this._delegate?.spreadsheetCSSFunctionsGroupSelectProperty?.(this, property);
    }

    spreadsheetCSSStyleDeclarationSectionStartEditingAdjacentRule(currentSection, delta)
    {
        let sections = this._sections.filter((section) => section === currentSection || section.editable);
        let section = sections[sections.indexOf(currentSection) + delta];
        if (!section)
            return;

        if (delta < 0)
            section.startEditingLastField();
        else
            section.startEditingFirstGroupingOrRuleSelector();
    }

    spreadsheetCSSStyleDeclarationSectionSetAllPropertyVisibilityMode(section, propertyVisibilityMode)
    {
        for (let section of this._sections)
            section.propertyVisibilityMode = propertyVisibilityMode;
    }

    spreadsheetCSSStyleDeclarationSectionStyleLockedChanged(section, locked)
    {
        if (!locked && this._shouldRefreshSections)
            this.needsLayout();
    }

    spreadsheetCSSStyleDeclarationSectionShowFunction(section, name)
    {
        this.revealFunction(name);
    }

    // Protected

    layout()
    {
        super.layout();

        // The sections are created again when the rules change, but not while one of their declarations is edited.
        if (!this._shouldRefreshSections || this.hasLockedStyle)
            return;

        this._shouldRefreshSections = false;

        for (let section of this._sections)
            this.removeSubview(section);

        let functionRules = this._nodeStyles?.functionRules || [];
        this._sections = functionRules.map((rule) => {
            let section = this._sectionForStyle.getOrInsertComputed(rule.style, (style) => new WI.SpreadsheetCSSStyleDeclarationSection(this, style));
            this._sectionsElement.appendChild(section.element);
            this.addSubview(section);
            section.needsLayout();
            return section;
        });

        // The rules with the declarations of the same @function rule have the same grouping for it.
        let functionCount = new Set(functionRules.map((rule) => rule.groupings.find((grouping) => grouping.type === WI.CSSGrouping.Type.FunctionRule))).size;
        this._countElement.textContent = functionCount ? functionCount.toLocaleString() : "";
        this.element.hidden = !functionCount;
    }

    // Private

    _updateCollapsed()
    {
        let collapsed = this.collapsed;
        this.element.classList.toggle("collapsed", collapsed);
        this._headerElement.setAttribute("aria-expanded", !collapsed);
        this._sectionsElement.hidden = collapsed;
        this._resizer.element.hidden = collapsed;
        this._setMaximumHeight(this._maximumHeightSetting.value);
    }

    // The group is as tall as its functions, up to a part of the sidebar, unless it was resized.
    _setMaximumHeight(maximumHeight)
    {
        this.element.classList.toggle("resized", !!maximumHeight);
        this._sectionsElement.style.maxHeight = maximumHeight ? maximumHeight + "px" : "";
    }

    _handleHeaderClick(event)
    {
        this.collapsed = !this.collapsed;
    }

    _handleHeaderKeyDown(event)
    {
        if (event.key !== "Enter" && event.key !== " ")
            return;

        event.stop();
        this.collapsed = !this.collapsed;
    }

    _handleNodeStylesRefreshed(event)
    {
        if (!event.data.significantChange)
            return;

        this._shouldRefreshSections = true;
        this.needsLayout();
    }
};

WI.SpreadsheetCSSFunctionsGroup.MinimumHeight = 50;
