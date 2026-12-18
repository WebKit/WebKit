/*
 * Copyright (C) 2013-2026 Apple Inc. All rights reserved.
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

WI.CSSManager = class CSSManager extends WI.Object
{
    constructor()
    {
        super();

        WI.Frame.addEventListener(WI.Frame.Event.MainResourceDidChange, this._mainResourceDidChange, this);
        WI.Frame.addEventListener(WI.Frame.Event.ResourceWasAdded, this._resourceAdded, this);
        WI.Frame.addEventListener(WI.Frame.Event.ChildFrameWasAdded, this._handleChildFrameWasAdded, this);
        WI.Resource.addEventListener(WI.SourceCode.Event.ContentDidChange, this._resourceContentDidChange, this);
        WI.Resource.addEventListener(WI.Resource.Event.TypeDidChange, this._resourceTypeDidChange, this);

        WI.DOMNode.addEventListener(WI.DOMNode.Event.AttributeModified, this._nodeAttributesDidChange, this);
        WI.DOMNode.addEventListener(WI.DOMNode.Event.AttributeRemoved, this._nodeAttributesDidChange, this);
        WI.DOMNode.addEventListener(WI.DOMNode.Event.EnabledPseudoClassesChanged, this._nodePseudoClassesDidChange, this);

        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, this._handleTargetRemoved, this);
        WI.domManager.addEventListener(WI.DOMManager.Event.DocumentUpdated, this._handleDocumentUpdated, this);

        this._colorFormatSetting = new WI.Setting("default-color-format", WI.Color.Format.Original);

        this._styleSheetIdentifierMap = new Map;
        this._frameIdentifierForStyleSheet = new WeakMap;
        this._styleSheetFrameURLMap = new Map;
        this._nodeStylesMap = {};
        this._modifiedStyles = new Map;
        this._defaultUserPreferences = new Map;
        this._overriddenUserPreferences = new Map;
        this._propertyNameCompletions = null;
        this._layoutContextTypeChangedMode = WI.CSSManager.LayoutContextTypeChangedMode.Observed;
    }

    // Target

    initializeTarget(target)
    {
        if (target.hasDomain("CSS")) {
            target.CSSAgent.enable();

            // Page targets get the mode once their document arrives, in `_handleDocumentUpdated`.
            if (target instanceof WI.FrameTarget && this._layoutContextTypeChangedMode !== WI.CSSManager.LayoutContextTypeChangedMode.Observed)
                this._setLayoutContextTypeChangedModeForTarget(target, this._layoutContextTypeChangedMode);
        }
    }

    initializeBackendTargetForSiteIsolation(target)
    {
        // A Print Styles toggle made before the first frame target was set on the page targets only.
        if (WI.printStylesEnabled && target.hasCommand("Page.setEmulatedMedia"))
            target.PageAgent.setEmulatedMedia("print");

        // Likewise for user preference overrides.
        // COMPATIBILITY (macOS 27.3, iOS 27.3): Page.overrideUserPreference did not support the WebPage target yet.
        if (target.hasCommand("Page.overrideUserPreference")) {
            for (let [preference, value] of this._overriddenUserPreferences) {
                if (InspectorBackend.Enum.Page.UserPreferenceName[preference])
                    target.PageAgent.overrideUserPreference(preference, value);
            }
        }
    }

    initializeCSSPropertyNameCompletions(target)
    {
        console.assert(target.hasDomain("CSS"));

        if (this._propertyNameCompletions)
            return;

        target.CSSAgent.getSupportedCSSProperties((error, properties, colors) => {
            if (error)
                return;

            for (let property of properties) {
                if (property.aliases) {
                    for (let alias of property.aliases)
                        WI.CSSKeywordCompletions.PropertyNameForAlias.set(alias, property.name);
                }

                if (property.longhands) {
                    for (let longhand of property.longhands) {
                        WI.CSSKeywordCompletions.LonghandPropertyNamesForShorthandPropertyName.add(property.name, longhand);
                        WI.CSSKeywordCompletions.ShorthandPropertyNamesForLonghandPropertyName.add(longhand, property.name);
                    }
                }

                if (property.values) {
                    for (let value of property.values)
                        WI.CSSKeywordCompletions.KeywordsForPropertyName.add(property.name, value);
                }

                if (property.inherited)
                    WI.CSSKeywordCompletions.InheritedPropertyNames.add(property.name);

                // COMPATIBILITY (macOS X.Y, iOS X.Y): the `isColorAware` property of `CSS.CSSPropertyInfo` did not exist yet.
                if (property.isColorAware)
                    WI.CSSKeywordCompletions.ColorAwareProperties.add(property.name);

                // COMPATIBILITY (macOS X.Y, iOS X.Y): the `isEasingAware` property of `CSS.CSSPropertyInfo` did not exist yet.
                if (property.isEasingAware)
                    WI.CSSKeywordCompletions.EasingAwareProperties.add(property.name);
            }

            if (!colors) {
                let supportedNames = new Set(properties.flatMap((property) => [property.name, ...(property.aliases || [])]));
                for (let [name, keywords] of Object.entries(WI.CSSKeywordCompletions.LegacyKeywordsForPropertyName)) {
                    if (!supportedNames.has(name))
                        continue;
                    for (let keyword of keywords)
                        WI.CSSKeywordCompletions.KeywordsForPropertyName.add(name, keyword);
                }
            }

            // COMPATIBILITY (macOS X.Y, iOS X.Y): the `colors` result of `CSS.getSupportedCSSProperties` did not exist yet.
            if (colors)
                WI.CSSKeywordCompletions.ColorValues = colors;

            this._propertyNameCompletions = new WI.CSSPropertyNameCompletions(properties);

            // CodeMirror is not included by tests so we shouldn't assume it always exists.
            // If it isn't available we skip MIME type associations.
            if (!window.CodeMirror)
                return;

            let propertyNamesForCodeMirror = {};
            let valueKeywordsForCodeMirror = {"inherit": true, "var": true, "env": true};
            for (let keyword of WI.CSSKeywordCompletions.UniversalKeywords)
                valueKeywordsForCodeMirror[keyword] = true;
            let colorKeywordsForCodeMirror = {};

            function nameForCodeMirror(name) {
                // CodeMirror parses the vendor prefix separate from the property or keyword name,
                // so we need to strip vendor prefixes from our names. Also strip function parenthesis.
                return name.replace(/^-[^-]+-/, "").replace(/\(\)$/, "").toLowerCase();
            }

            for (let property of properties) {
                // Properties can also be value keywords, like when used in a transition.
                // So we add them to both lists.
                let codeMirrorPropertyName = nameForCodeMirror(property.name);
                propertyNamesForCodeMirror[codeMirrorPropertyName] = true;
                valueKeywordsForCodeMirror[codeMirrorPropertyName] = true;
            }

            for (let [propertyName, keyword] of WI.CSSKeywordCompletions.KeywordsForPropertyName) {
                // Skip numbers, like the ones defined for font-weight.
                if (keyword === WI.CSSKeywordCompletions.AllPropertyNamesPlaceholder || !isNaN(Number(keyword)))
                    continue;
                valueKeywordsForCodeMirror[nameForCodeMirror(keyword)] = true;
            }

            for (let color of WI.CSSKeywordCompletions.ColorValues)
                colorKeywordsForCodeMirror[nameForCodeMirror(color)] = true;

            // TODO: Remove these keywords once they are built-in codemirror or once we get values from WebKit itself.
            valueKeywordsForCodeMirror["conic-gradient"] = true;
            valueKeywordsForCodeMirror["repeating-conic-gradient"] = true;

            function updateCodeMirrorCSSMode(mimeType) {
                let modeSpec = CodeMirror.resolveMode(mimeType);

                console.assert(modeSpec.propertyKeywords);
                console.assert(modeSpec.valueKeywords);
                console.assert(modeSpec.colorKeywords);

                modeSpec.propertyKeywords = propertyNamesForCodeMirror;
                modeSpec.valueKeywords = valueKeywordsForCodeMirror;
                modeSpec.colorKeywords = colorKeywordsForCodeMirror;

                CodeMirror.defineMIME(mimeType, modeSpec);
            }

            updateCodeMirrorCSSMode("text/css");
            updateCodeMirrorCSSMode("text/x-scss");
        });

        if (target.hasCommand("CSS.getSupportedSystemFontFamilyNames")) {
            target.CSSAgent.getSupportedSystemFontFamilyNames((error, fontFamilyNames) =>{
                if (error)
                    return;

                for (let fontFamilyName of fontFamilyNames) {
                    WI.CSSKeywordCompletions.KeywordsForPropertyName.add("font-family", fontFamilyName);
                    WI.CSSKeywordCompletions.KeywordsForPropertyName.add("font", fontFamilyName);
                }
            });
        }
    }

    // Static

    static supportsInspectorStyleSheet()
    {
        return InspectorBackend.hasCommand("CSS.createStyleSheet");
    }

    static protocolStyleSheetOriginToEnum(origin)
    {
        switch (origin) {
        case InspectorBackend.Enum.CSS.StyleSheetOrigin.User:
            return WI.CSSStyleSheet.Type.User;

        case InspectorBackend.Enum.CSS.StyleSheetOrigin.UserAgent:
            return WI.CSSStyleSheet.Type.UserAgent;

        case InspectorBackend.Enum.CSS.StyleSheetOrigin.Inspector:
            return WI.CSSStyleSheet.Type.Inspector;
        }

        // COMPATIBILITY (iOS 14): CSS.StyleSheetOrigin.Regular was replaced with CSS.StyleSheetOrigin.Author.
        console.assert(!InspectorBackend.Enum.CSS.StyleSheetOrigin.Author || origin === InspectorBackend.Enum.CSS.StyleSheetOrigin.Author);
        console.assert(!InspectorBackend.Enum.CSS.StyleSheetOrigin.Regular || origin === InspectorBackend.Enum.CSS.StyleSheetOrigin.Regular);
        return WI.CSSStyleSheet.Type.Author;
    }

    static protocolGroupingTypeToEnum(type)
    {
        // COMPATIBILITY (iOS 13): CSS.Grouping did not exist yet.
        if (!InspectorBackend.Enum.CSS.Grouping) {
            switch (type) {
            case "mediaRule":
                return WI.CSSGrouping.Type.MediaRule;
            case "importRule":
                return WI.CSSGrouping.Type.MediaImportRule;
            case "linkedSheet":
                return WI.CSSGrouping.Type.MediaLinkNode;
            case "inlineSheet":
                return WI.CSSGrouping.Type.MediaStyleNode;
            }
        }
        return type;
    }

    static displayNameForPseudoId(pseudoId)
    {
        switch (pseudoId) {
        case CSSManager.PseudoSelectorNames.FirstLine:
            return WI.unlocalizedString("::first-line");
        case CSSManager.PseudoSelectorNames.FirstLetter:
            return WI.unlocalizedString("::first-letter");
        case CSSManager.PseudoSelectorNames.Highlight:
            return WI.unlocalizedString("::highlight");
        case CSSManager.PseudoSelectorNames.GrammarError:
            return WI.unlocalizedString("::grammar-error");
        case CSSManager.PseudoSelectorNames.Marker:
            return WI.unlocalizedString("::marker");
        case CSSManager.PseudoSelectorNames.Before:
            return WI.unlocalizedString("::before");
        case CSSManager.PseudoSelectorNames.After:
            return WI.unlocalizedString("::after");
        case CSSManager.PseudoSelectorNames.Selection:
            return WI.unlocalizedString("::selection");
        case CSSManager.PseudoSelectorNames.Backdrop:
            return WI.unlocalizedString("::backdrop");
        case CSSManager.PseudoSelectorNames.SpellingError:
            return WI.unlocalizedString("::spelling-error");
        case CSSManager.PseudoSelectorNames.Checkmark:
            return WI.unlocalizedString("::checkmark");
        case CSSManager.PseudoSelectorNames.PickerIcon:
            return WI.unlocalizedString("::picker-icon");
        case CSSManager.PseudoSelectorNames.TargetText:
            return WI.unlocalizedString("::target-text");
        case CSSManager.PseudoSelectorNames.SliderFill:
            return WI.unlocalizedString("::slider-fill");
        case CSSManager.PseudoSelectorNames.SliderThumb:
            return WI.unlocalizedString("::slider-thumb");
        case CSSManager.PseudoSelectorNames.SliderTrack:
            return WI.unlocalizedString("::slider-track");
        case CSSManager.PseudoSelectorNames.Placeholder:
            return WI.unlocalizedString("::placeholder");
        case CSSManager.PseudoSelectorNames.FileSelectorButton:
            return WI.unlocalizedString("::file-selector-button");
        case CSSManager.PseudoSelectorNames.ViewTransition:
            return WI.unlocalizedString("::view-transition");
        case CSSManager.PseudoSelectorNames.ViewTransitionGroup:
            return WI.unlocalizedString("::view-transition-group");
        case CSSManager.PseudoSelectorNames.ViewTransitionImagePair:
            return WI.unlocalizedString("::view-transition-image-pair");
        case CSSManager.PseudoSelectorNames.ViewTransitionNew:
            return WI.unlocalizedString("::view-transition-new");
        case CSSManager.PseudoSelectorNames.ViewTransitionOld:
            return WI.unlocalizedString("::view-transition-old");
        // COMPATIBILITY (iOS 17.0): PseudoId unprefixed aliases for prefixed protocol names.
        case CSSManager.PseudoSelectorNames.WebKitResizer:
        case "resizer":
            return WI.unlocalizedString("::-webkit-resizer");
        case CSSManager.PseudoSelectorNames.WebKitScrollbar:
        case "scrollbar":
            return WI.unlocalizedString("::-webkit-scrollbar");
        case CSSManager.PseudoSelectorNames.WebKitScrollbarThumb:
        case "scrollbar-thumb":
            return WI.unlocalizedString("::-webkit-scrollbar-thumb");
        case CSSManager.PseudoSelectorNames.WebKitScrollbarButton:
        case "scrollbar-button":
            return WI.unlocalizedString("::-webkit-scrollbar-button");
        case CSSManager.PseudoSelectorNames.WebKitScrollbarTrack:
        case "scrollbar-track":
            return WI.unlocalizedString("::-webkit-scrollbar-track");
        case CSSManager.PseudoSelectorNames.WebKitScrollbarTrackPiece:
        case "scrollbar-track-piece":
            return WI.unlocalizedString("::-webkit-scrollbar-track-piece");
        case CSSManager.PseudoSelectorNames.WebKitScrollbarCorner:
        case "scrollbar-corner":
            return WI.unlocalizedString("::-webkit-scrollbar-corner");

        default:
            console.assert(false, pseudoId);
            return "";
        }
    }

    static displayNameForForceablePseudoClass(pseudoClass)
    {
        switch (pseudoClass) {
        case WI.CSSManager.ForceablePseudoClass.Active:
            return WI.unlocalizedString(":active");
        case WI.CSSManager.ForceablePseudoClass.Focus:
            return WI.unlocalizedString(":focus");
        case WI.CSSManager.ForceablePseudoClass.FocusVisible:
            return WI.unlocalizedString(":focus-visible");
        case WI.CSSManager.ForceablePseudoClass.FocusWithin:
            return WI.unlocalizedString(":focus-within");
        case WI.CSSManager.ForceablePseudoClass.Hover:
            return WI.unlocalizedString(":hover");
        case WI.CSSManager.ForceablePseudoClass.Target:
            return WI.unlocalizedString(":target");
        case WI.CSSManager.ForceablePseudoClass.Visited:
            return WI.unlocalizedString(":visited");
        }

        console.assert(false, pseudoClass);
        return "";
    }

    // Public

    get propertyNameCompletions() { return this._propertyNameCompletions; }

    get overriddenUserPreferences() { return this._overriddenUserPreferences; }

    get defaultUserPreferences() { return this._defaultUserPreferences; }

    get preferredColorFormat()
    {
        return this._colorFormatSetting.value;
    }

    get styleSheets()
    {
        return Array.from(this._styleSheetIdentifierMap.values());
    }

    get supportsOverrideUserPreference()
    {
        return InspectorBackend.hasCommand("Page.overrideUserPreference") && this._defaultUserPreferences.size;
    }

    get supportsOverrideColorScheme()
    {
        // A backend for a platform that does not support color schemes will not dispatch an initial event (Page.defaultAppearanceDidChange or Page.defaultUserPreferencesDidChange)
        // with the default value for the color scheme preference which gets stored on the frontend.

        // COMPATIBILITY (macOS 13.0, iOS 16.0): `PrefersColorScheme` value for `Page.UserPreferenceName` did not exist yet.
        return this._defaultUserPreferences.has(InspectorBackend.Enum.Page.UserPreferenceName?.PrefersColorScheme) || this._defaultUserPreferences.has(WI.CSSManager.ForcedAppearancePreference);
    }

    // COMPATIBILITY (macOS 13, iOS 16.0): `Page.setForcedAppearance()` was removed in favor of `Page.overrideUserPreference()`
    setForcedAppearance(name)
    {
        let commandArguments = {};

        switch (name) {
        case WI.CSSManager.Appearance.Light:
            commandArguments.appearance = InspectorBackend.Enum.Page.Appearance.Light;
            break;

        case WI.CSSManager.Appearance.Dark:
            commandArguments.appearance = InspectorBackend.Enum.Page.Appearance.Dark;
            break;

        case null:
            // COMPATIBILITY (iOS 14): the `appearance`` parameter of `Page.setForcedAppearance` was not optional.
            // Since support can't be tested directly, check for the `options`` parameter of `DOMDebugger.setDOMBreakpoint` (iOS 14.0+).
            // FIXME: Use explicit version checking once https://webkit.org/b/148680 is fixed.
            if (!InspectorBackend.hasCommand("DOMDebugger.setDOMBreakpoint", "options"))
                commandArguments.appearance = "";
            break;

        default:
            console.assert(false, name);
            return;
        }

        let target = WI.assumingMainTarget();
        return target.PageAgent.setForcedAppearance.invoke(commandArguments);
    }

    set layoutContextTypeChangedMode(layoutContextTypeChangedMode)
    {
        this._layoutContextTypeChangedMode = layoutContextTypeChangedMode;

        for (let target of WI.targets)
            this._setLayoutContextTypeChangedModeForTarget(target, layoutContextTypeChangedMode);
    }

    canForcePseudoClass(pseudoClass)
    {
        if (!InspectorBackend.hasCommand("CSS.forcePseudoState"))
            return false;

        if (!pseudoClass)
            return true;

        switch (pseudoClass) {
        case WI.CSSManager.ForceablePseudoClass.Active:
        case WI.CSSManager.ForceablePseudoClass.Focus:
        case WI.CSSManager.ForceablePseudoClass.Hover:
        case WI.CSSManager.ForceablePseudoClass.Visited:
            return true;

        case WI.CSSManager.ForceablePseudoClass.FocusVisible:
        case WI.CSSManager.ForceablePseudoClass.FocusWithin:
        case WI.CSSManager.ForceablePseudoClass.Target:
            // COMPATIBILITY (iOS 15.4): CSS.ForceablePseudoClass did not exist yet.
            return !!InspectorBackend.Enum.CSS.ForceablePseudoClass;
        }

        console.assert(false, pseudoClass);
        return false;
    }

    overrideUserPreference(preference, value)
    {
        // An optional protocol argument is omitted only when it is undefined, so a removed (null) value must become undefined.
        let protocolValue = value || undefined;

        let promises = [];
        // With frame targets, the WebPage target sends the user preference to every process hosting a frame of the page.
        // COMPATIBILITY (macOS 27.3, iOS 27.3): Page.overrideUserPreference did not support the WebPage target yet.
        if (WI.networkManager.enabledPageForSiteIsolation && WI.backendTarget?.hasCommand("Page.overrideUserPreference")) {
            if (InspectorBackend.Enum.Page.UserPreferenceName[preference])
                promises.push(WI.backendTarget.PageAgent.overrideUserPreference(preference, protocolValue));
        } else {
            for (let target of WI.targets) {
                // COMPATIBILITY (macOS 13.0, iOS 16.0): `Page.overrideUserPreference()` did not exist yet.
                if (target.hasCommand("Page.overrideUserPreference") && InspectorBackend.Enum.Page.UserPreferenceName[preference])
                    promises.push(target.PageAgent.overrideUserPreference(preference, protocolValue));

                // COMPATIBILITY (macOS 13, iOS 16.0): `Page.setForcedAppearance()` was removed in favor of `Page.overrideUserPreference()`
                if (preference === WI.CSSManager.ForcedAppearancePreference && target.hasCommand("Page.setForcedAppearance"))
                    promises.push(this.setForcedAppearance(value || null));
            }
        }

        if (value)
            this._overriddenUserPreferences.set(preference, value);
        else
            this._overriddenUserPreferences.delete(preference);

        Promise.allSettled(promises).then(() => {
            this.mediaQueryResultChanged();
            this.dispatchEventToListeners(WI.CSSManager.Event.OverriddenUserPreferencesDidChange);
        })
    }

    propertyNameHasOtherVendorPrefix(name)
    {
        if (!name || name.length < 4 || name.charAt(0) !== "-")
            return false;

        var match = name.match(/^(?:-moz-|-ms-|-o-|-epub-)/);
        if (!match)
            return false;

        return true;
    }

    propertyValueHasOtherVendorKeyword(value)
    {
        var match = value.match(/(?:-moz-|-ms-|-o-|-epub-)[-\w]+/);
        if (!match)
            return false;

        return true;
    }

    canonicalNameForPropertyName(name)
    {
        if (!name || name.length < 8 || name.charAt(0) !== "-")
            return name;

        // Keep in sync with prefix list from Source/WebInspectorUI/Scripts/update-inspector-css-documentation
        var match = name.match(/^(?:-webkit-|-khtml-|-apple-)(.+)/);
        if (!match)
            return name;

        return match[1];
    }

    styleSheetForIdentifier(id, target)
    {
        let key = CSSManager.keyForStyleSheet(id, target);
        let styleSheet = this._styleSheetIdentifierMap.get(key);
        if (styleSheet)
            return styleSheet;

        styleSheet = new WI.CSSStyleSheet(id, target);
        this._styleSheetIdentifierMap.set(key, styleSheet);
        return styleSheet;
    }

    stylesForNode(node)
    {
        if (node.id in this._nodeStylesMap)
            return this._nodeStylesMap[node.id];

        var styles = new WI.DOMNodeStyles(node);
        this._nodeStylesMap[node.id] = styles;
        return styles;
    }

    inspectorStyleSheetsForFrame(frame)
    {
        return this.styleSheets.filter((styleSheet) => styleSheet.isInspectorStyleSheet() && styleSheet.parentFrame === frame);
    }

    preferredInspectorStyleSheetForFrame(frame, callback, target)
    {
        var inspectorStyleSheets = this.inspectorStyleSheetsForFrame(frame);
        for (let styleSheet of inspectorStyleSheets) {
            if (styleSheet[WI.CSSManager.PreferredInspectorStyleSheetSymbol]) {
                callback(styleSheet);
                return;
            }
        }

        target ||= this._frameTargetReportingStyleSheetsForFrame(frame);

        let agentTarget = target || WI.assumingMainTarget();
        agentTarget.CSSAgent.createStyleSheet(frame.id, function(error, styleSheetId) {
            if (error || !styleSheetId) {
                WI.reportInternalError(error || styleSheetId);
                return;
            }

            const url = null;
            let styleSheet = WI.cssManager.styleSheetForIdentifier(styleSheetId, target);
            styleSheet.updateInfo(url, frame, styleSheet.origin, styleSheet.isInlineStyleTag(), styleSheet.startLineNumber, styleSheet.startColumnNumber);
            styleSheet[WI.CSSManager.PreferredInspectorStyleSheetSymbol] = true;
            callback(styleSheet);
        });
    }

    setEmulatedMediaForPrintStyles(mediaType)
    {
        // With frame targets, the WebPage target sends the media type to every process hosting a frame of the page.
        // COMPATIBILITY (macOS 27.3, iOS 27.3): Page.setEmulatedMedia did not support the WebPage target yet.
        if (WI.networkManager.enabledPageForSiteIsolation && WI.backendTarget?.hasCommand("Page.setEmulatedMedia")) {
            WI.backendTarget.PageAgent.setEmulatedMedia(mediaType);
            return;
        }

        this._setEmulatedMediaForPrintStylesWithoutFrameTargets(mediaType);
    }

    mediaTypeChanged()
    {
        // Act the same as if media queries changed.
        this.mediaQueryResultChanged();
    }

    get modifiedStyles()
    {
        return Array.from(this._modifiedStyles.values());
    }

    addModifiedStyle(style)
    {
        this._modifiedStyles.set(style.stringId, style);

        this.dispatchEventToListeners(WI.CSSManager.Event.ModifiedStylesChanged);
    }

    getModifiedStyle(style)
    {
        return this._modifiedStyles.get(style.stringId);
    }

    removeModifiedStyle(style)
    {
        this._modifiedStyles.delete(style.stringId);

        this.dispatchEventToListeners(WI.CSSManager.Event.ModifiedStylesChanged);
    }

    // PageObserver

    // COMPATIBILITY (macOS 13, iOS 16.0): `Page.defaultAppearanceDidChange` was removed in favor of `Page.defaultUserPreferencesDidChange`
    defaultAppearanceDidChange(protocolName)
    {
        let appearance = null;

        switch (protocolName) {
        case InspectorBackend.Enum.Page.Appearance.Light:
            appearance = WI.CSSManager.Appearance.Light;
            break;

        case InspectorBackend.Enum.Page.Appearance.Dark:
            appearance = WI.CSSManager.Appearance.Dark;
            break;

        default:
            console.assert(false, protocolName);
            break;
        }

        this.mediaQueryResultChanged();

        this._defaultUserPreferences.set(WI.CSSManager.ForcedAppearancePreference, appearance);

        this.dispatchEventToListeners(WI.CSSManager.Event.DefaultUserPreferencesDidChange);
    }

    defaultUserPreferencesDidChange(userPreferences)
    {
        this._defaultUserPreferences.clear();

        for (let userPreference of userPreferences)
            this._defaultUserPreferences.set(userPreference.name, userPreference.value)

        this.dispatchEventToListeners(WI.CSSManager.Event.DefaultUserPreferencesDidChange);
    }

    // CSSObserver

    fontDataChanged(target)
    {
        for (let key in this._nodeStylesMap) {
            let nodeStyles = this._nodeStylesMap[key];
            if ((nodeStyles.node.owningTarget || WI.assumingMainTarget()) !== target)
                continue;
            nodeStyles.fontDataChanged();
        }
    }

    mediaQueryResultChanged()
    {
        for (var key in this._nodeStylesMap)
            this._nodeStylesMap[key].mediaQueryResultDidChange();
    }

    styleSheetChanged(styleSheetIdentifier, target)
    {
        var styleSheet = this.styleSheetForIdentifier(styleSheetIdentifier, target);
        console.assert(styleSheet);

        // Do not observe inline styles
        if (styleSheet.isInlineStyleAttributeStyleSheet())
            return;

        if (!styleSheet.noteContentDidChange())
            return;

        this._updateResourceContent(styleSheet);
    }

    styleSheetAdded(styleSheetInfo, target)
    {
        let key = CSSManager.keyForStyleSheet(styleSheetInfo.styleSheetId, target);
        if (this._styleSheetIdentifierMap.has(key))
            return;

        let styleSheet = this.styleSheetForIdentifier(styleSheetInfo.styleSheetId, target);
        let parentFrame = WI.networkManager.frameForIdentifier(styleSheetInfo.frameId);
        let origin = WI.CSSManager.protocolStyleSheetOriginToEnum(styleSheetInfo.origin);
        styleSheet.updateInfo(styleSheetInfo.sourceURL, parentFrame, origin, styleSheetInfo.isInline, styleSheetInfo.startLine, styleSheetInfo.startColumn);

        // A style sheet can be reported before the frame model has its frame, or while it still has the previous page's frames.
        // See `_updateParentFramesOfStyleSheets()`.
        this._frameIdentifierForStyleSheet.set(styleSheet, styleSheetInfo.frameId);

        this.dispatchEventToListeners(WI.CSSManager.Event.StyleSheetAdded, {styleSheet});
    }

    styleSheetRemoved(styleSheetIdentifier, target)
    {
        let key = CSSManager.keyForStyleSheet(styleSheetIdentifier, target);
        let styleSheet = this._styleSheetIdentifierMap.get(key);
        console.assert(styleSheet, "Attempted to remove a CSSStyleSheet that was not tracked");
        if (!styleSheet)
            return;

        this._styleSheetIdentifierMap.delete(key);
        styleSheet.releaseDisplayName();

        this.dispatchEventToListeners(WI.CSSManager.Event.StyleSheetRemoved, {styleSheet});
    }

    // Private

    static keyForStyleSheet(rawId, target)
    {
        if (target instanceof WI.FrameTarget)
            return `${target.identifier}:${rawId}`;
        return rawId;
    }

    _setEmulatedMediaForPrintStylesWithoutFrameTargets(mediaType)
    {
        // Each page target applies the media type in its own process. Remove this once every page has frame targets.
        for (let target of WI.targets) {
            if (target.hasCommand("Page.setEmulatedMedia"))
                target.PageAgent.setEmulatedMedia(mediaType);
        }
    }

    _setLayoutContextTypeChangedModeForTarget(target, mode)
    {
        // COMPATIBILITY (iOS 14.5): CSS.setLayoutContextTypeChangedMode did not exist.
        if (target.hasCommand("CSS.setLayoutContextTypeChangedMode"))
            target.CSSAgent.setLayoutContextTypeChangedMode(mode);
    }

    _handleDocumentUpdated(event)
    {
        // A main-frame load resets the mode in InspectorCSSAgent, which can push nodes only after the frontend has the new document.
        if (!event.data.document || this._layoutContextTypeChangedMode === WI.CSSManager.LayoutContextTypeChangedMode.Observed)
            return;

        this._setLayoutContextTypeChangedModeForTarget(WI.pageTarget, this._layoutContextTypeChangedMode);
    }

    _handleTargetRemoved(event)
    {
        let {target} = event.data;
        if (!(target instanceof WI.FrameTarget) && !(target instanceof WI.PageTarget))
            return;

        // A page target's style sheet identifiers are not prefixed with the target, so a new page target can reuse them.
        let removedKeys = [];
        for (let [key, styleSheet] of this._styleSheetIdentifierMap) {
            if (styleSheet.owningTarget === target)
                removedKeys.push(key);
        }
        for (let key of removedKeys) {
            let styleSheet = this._styleSheetIdentifierMap.get(key);
            this._styleSheetIdentifierMap.delete(key);
            styleSheet.releaseDisplayName();
            this.dispatchEventToListeners(WI.CSSManager.Event.StyleSheetRemoved, {styleSheet});
        }
    }

    _handleChildFrameWasAdded(event)
    {
        this._updateParentFramesOfStyleSheets();
    }

    // Editing a rule finds the style sheet's resource through its parent frame.
    _updateParentFramesOfStyleSheets()
    {
        for (let styleSheet of this._styleSheetIdentifierMap.values()) {
            let frame = WI.networkManager.frameForIdentifier(this._frameIdentifierForStyleSheet.get(styleSheet));
            if (frame && frame !== styleSheet.parentFrame)
                styleSheet.updateParentFrame(frame);
        }
    }

    _nodePseudoClassesDidChange(event)
    {
        var node = event.target;

        // FIXME: <https://webkit.org/b/333950> Changes to a slot-chain ancestor do not refresh a slotted element's inherited styles.
        for (var key in this._nodeStylesMap) {
            var nodeStyles = this._nodeStylesMap[key];
            if (nodeStyles.node !== node && !nodeStyles.node.isDescendant(node))
                continue;
            nodeStyles.pseudoClassesDidChange(node);
        }
    }

    _nodeAttributesDidChange(event)
    {
        var node = event.target;

        // FIXME: <https://webkit.org/b/333950> Changes to a slot-chain ancestor do not refresh a slotted element's inherited styles.
        for (var key in this._nodeStylesMap) {
            var nodeStyles = this._nodeStylesMap[key];
            if (nodeStyles.node !== node && !nodeStyles.node.isDescendant(node))
                continue;
            nodeStyles.attributeDidChange(node, event.data.name);
        }
    }

    _mainResourceDidChange(event)
    {
        console.assert(event.target instanceof WI.Frame);

        if (!event.target.isMainFrame())
            return;

        // Clear our maps when the main frame navigates, except for the style sheets of targets that belong to the new page.
        let {newPageTargets} = event.data;
        for (let [key, styleSheet] of this._styleSheetIdentifierMap) {
            if (newPageTargets?.has(styleSheet.owningTarget))
                continue;

            styleSheet.releaseDisplayName();
            this._styleSheetIdentifierMap.delete(key);
        }

        // A page target transition builds a new frame model, so the kept style sheets may refer to frames of the previous one.
        this._updateParentFramesOfStyleSheets();

        this._styleSheetFrameURLMap.clear();
        this._modifiedStyles.clear();

        // COMPATIBILITY (macOS 13.3, iOS 16.4): the `PrefersColorScheme` override used to be cleared on main frame navigation
        // Since support can't be tested directly, check for the `reason` parameter of `Console.messagesCleared` as that change shipped in the same release.
        // FIXME: Use explicit version checking once <https://webkit.org/b/148680> is fixed.
        if (!InspectorBackend.hasEvent("Console.messagesCleared", "reason")) {
            this._overriddenUserPreferences.delete(InspectorBackend.Enum.Page.UserPreferenceName.PrefersColorScheme);
            this.dispatchEventToListeners(WI.CSSManager.Event.OverriddenUserPreferencesDidChange);
        }

        this._nodeStylesMap = {};
    }

    _resourceAdded(event)
    {
        console.assert(event.target instanceof WI.Frame);

        var resource = event.data.resource;
        console.assert(resource);

        if (resource.type !== WI.Resource.Type.StyleSheet)
            return;

        this._clearStyleSheetsForResource(resource);
    }

    _resourceTypeDidChange(event)
    {
        console.assert(event.target instanceof WI.Resource);

        var resource = event.target;
        if (resource.type !== WI.Resource.Type.StyleSheet)
            return;

        this._clearStyleSheetsForResource(resource);
    }

    _clearStyleSheetsForResource(resource)
    {
        // Clear known stylesheets for this URL and frame. This will cause the style sheets to
        // be updated next time _fetchInfoForAllStyleSheets is called.
        this._styleSheetFrameURLMap.delete(this._frameURLMapKey(resource.parentFrame, resource.url));
    }

    _frameURLMapKey(frame, url)
    {
        return frame.id + ":" + url;
    }

    _lookupStyleSheetForResource(resource, callback)
    {
        this._lookupStyleSheet(resource.parentFrame, resource.url, callback);
    }

    _lookupStyleSheet(frame, url, callback)
    {
        console.assert(frame instanceof WI.Frame);

        let key = this._frameURLMapKey(frame, url);

        function styleSheetsFetched()
        {
            callback(this._styleSheetFrameURLMap.get(key) || null);
        }

        let styleSheet = this._styleSheetFrameURLMap.get(key) || null;
        if (styleSheet)
            callback(styleSheet);
        else
            this._fetchInfoForAllStyleSheets(styleSheetsFetched.bind(this), this._frameTargetReportingStyleSheetsForFrame(frame));
    }

    _fetchInfoForAllStyleSheets(callback, target)
    {
        console.assert(typeof callback === "function");

        function processStyleSheets(error, styleSheets)
        {
            this._styleSheetFrameURLMap.clear();

            if (error) {
                callback();
                return;
            }

            for (let styleSheetInfo of styleSheets) {
                let parentFrame = WI.networkManager.frameForIdentifier(styleSheetInfo.frameId);
                let origin = WI.CSSManager.protocolStyleSheetOriginToEnum(styleSheetInfo.origin);

                let styleSheet = this.styleSheetForIdentifier(styleSheetInfo.styleSheetId, target);
                styleSheet.updateInfo(styleSheetInfo.sourceURL, parentFrame, origin, styleSheetInfo.isInline, styleSheetInfo.startLine, styleSheetInfo.startColumn);

                let key = this._frameURLMapKey(parentFrame, styleSheetInfo.sourceURL);
                this._styleSheetFrameURLMap.set(key, styleSheet);
            }

            callback();
        }

        let agentTarget = target || WI.assumingMainTarget();
        agentTarget.CSSAgent.getAllStyleSheets(processStyleSheets.bind(this));
    }

    // FIXME: <https://webkit.org/b/320938> Until frame targets report all local content, the page target reports
    // the style sheets of every frame in the main frame's process. Only a frame in another process needs its frame target.
    _frameTargetReportingStyleSheetsForFrame(frame)
    {
        if (frame.isMainFrame())
            return null;

        let target = frame.pageExecutionContext?.target;
        let mainFrameTarget = WI.networkManager.mainFrame?.pageExecutionContext?.target;
        if (!(target instanceof WI.FrameTarget) || !(mainFrameTarget instanceof WI.FrameTarget))
            return null;

        // Compare with the main frame's target: a frame target never changes process, but the page target can.
        if (target.processIdentifier === mainFrameTarget.processIdentifier)
            return null;

        return target;
    }

    _resourceContentDidChange(event)
    {
        var resource = event.target;
        if (resource === this._ignoreResourceContentDidChangeEventForResource)
            return;

        // Ignore changes to resource overrides, those are not live on the page.
        if (resource.localResourceOverride)
            return;

        // Ignore if it isn't a CSS style sheet.
        if (resource.type !== WI.Resource.Type.StyleSheet || resource.syntheticMIMEType !== "text/css")
            return;

        function applyStyleSheetChanges()
        {
            function styleSheetFound(styleSheet)
            {
                resource.__pendingChangeTimeout.cancel();

                console.assert(styleSheet);
                if (!styleSheet)
                    return;

                // To prevent updating a TextEditor's content while the user is typing in it we want to
                // ignore the next _updateResourceContent call.
                resource.__ignoreNextUpdateResourceContent = true;

                let revision = styleSheet.editableRevision;
                revision.updateRevisionContent(resource.content);
            }

            this._lookupStyleSheetForResource(resource, styleSheetFound.bind(this));
        }

        if (!resource.__pendingChangeTimeout)
            resource.__pendingChangeTimeout = new Throttler(applyStyleSheetChanges.bind(this), 100);
        resource.__pendingChangeTimeout.fire();
    }

    _updateResourceContent(styleSheet)
    {
        console.assert(styleSheet);

        // The url can be missing until _fetchInfoForAllStyleSheets runs, so styleSheetReady checks this again.
        function hasContentToUpdate()
        {
            return styleSheet.isInspectorStyleSheet() || !!(styleSheet.url && styleSheet.parentFrame?.resourcesForURL(styleSheet.url).find((resource) => resource.type === WI.Resource.Type.StyleSheet));
        }

        if (styleSheet.url && !hasContentToUpdate())
            return;

        function fetchedStyleSheetContent(parameters)
        {
            styleSheet.__pendingChangeTimeout.cancel();

            let representedObject = parameters.sourceCode;

            console.assert(representedObject.url);
            if (!representedObject.url)
                return;

            if (!styleSheet.isInspectorStyleSheet()) {
                // Only try to update stylesheet resources. Other resources, like documents, can contain
                // multiple stylesheets and we don't have the source ranges to update those.
                representedObject = representedObject.parentFrame.resourcesForURL(representedObject.url).find((resource) => resource.type === WI.Resource.Type.StyleSheet);
                if (!representedObject)
                    return;
            }

            if (representedObject.__ignoreNextUpdateResourceContent) {
                representedObject.__ignoreNextUpdateResourceContent = false;
                return;
            }

            if (styleSheet.isInspectorStyleSheet()) {
                // `requestContent` already stored the fetched text in the current revision. Updating the revision
                // again would make `handleCurrentRevisionContentChange` send that text back to the backend, where
                // it can land after a later edit, undo, or redo and silently revert it.
                styleSheet.dispatchEventToListeners(WI.SourceCode.Event.ContentDidChange);
                return;
            }

            this._ignoreResourceContentDidChangeEventForResource = representedObject;
            representedObject.editableRevision.updateRevisionContent(parameters.content);
            this._ignoreResourceContentDidChangeEventForResource = null;
        }

        function styleSheetReady()
        {
            if (!hasContentToUpdate())
                return;

            styleSheet.requestContent().then(fetchedStyleSheetContent.bind(this));
        }

        function applyStyleSheetChanges()
        {
            if (styleSheet.url)
                styleSheetReady.call(this);
            else
                this._fetchInfoForAllStyleSheets(styleSheetReady.bind(this));
        }

        if (!styleSheet.__pendingChangeTimeout)
            styleSheet.__pendingChangeTimeout = new Throttler(applyStyleSheetChanges.bind(this), 100);
        styleSheet.__pendingChangeTimeout.fire();
    }
};

WI.CSSManager.Event = {
    StyleSheetAdded: "css-manager-style-sheet-added",
    StyleSheetRemoved: "css-manager-style-sheet-removed",
    ModifiedStylesChanged: "css-manager-modified-styles-changed",
    DefaultUserPreferencesDidChange: "css-manager-default-user-preferences-did-change",
    OverriddenUserPreferencesDidChange: "css-manager-overriden-user-preferences-did-change",
};

WI.CSSManager.UserPreferenceDefaultValue = "System";

// COMPATIBILITY (macOS 13, iOS 16.0): `Page.setForcedAppearance()` was removed in favor of `Page.overrideUserPreference()`
WI.CSSManager.ForcedAppearancePreference = "ForcedAppearancePreference";
WI.CSSManager.Appearance = {
    Light: "Light",
    Dark: "Dark",
};

WI.CSSManager.PseudoSelectorNames = {
    After: "after",
    Before: "before",
    Backdrop: "backdrop",
    Checkmark: "checkmark",
    FileSelectorButton: "file-selector-button",
    FirstLetter: "first-letter",
    FirstLine: "first-line",
    Highlight: "highlight",
    GrammarError: "grammar-error",
    Marker: "marker",
    PickerIcon: "picker-icon",
    Placeholder: "placeholder",
    Selection: "selection",
    SpellingError: "spelling-error",
    TargetText: "target-text",
    SliderFill: "slider-fill",
    SliderThumb: "slider-thumb",
    SliderTrack: "slider-track",
    ViewTransition: "view-transition",
    ViewTransitionGroup: "view-transition-group",
    ViewTransitionImagePair: "view-transition-image-pair",
    ViewTransitionNew: "view-transition-new",
    ViewTransitionOld: "view-transition-old",
    WebKitResizer: "-webkit-resizer",
    WebKitScrollbar: "-webkit-scrollbar",
    WebKitScrollbarButton: "-webkit-scrollbar-button",
    WebKitScrollbarCorner: "-webkit-scrollbar-corner",
    WebKitScrollbarThumb: "-webkit-scrollbar-thumb",
    WebKitScrollbarTrack: "-webkit-scrollbar-track",
    WebKitScrollbarTrackPiece: "-webkit-scrollbar-track-piece",
};

WI.CSSManager.LayoutContextTypeChangedMode = {
    Observed: "observed",
    All: "all",
};

WI.CSSManager.PseudoElementNames = ["before", "after"];

WI.CSSManager.ForceablePseudoClass = {
    Active: "active",
    Focus: "focus",
    FocusVisible: "focus-visible",
    FocusWithin: "focus-within",
    Hover: "hover",
    Target: "target",
    Visited: "visited",
};

WI.CSSManager.PreferredInspectorStyleSheetSymbol = Symbol("css-manager-preferred-inspector-style-sheet");
