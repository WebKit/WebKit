/*
 * Copyright (C) 2026 Devin Rousso <webkit@devinrousso.com>. All rights reserved.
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
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

WI.BootstrapScript = class BootstrapScript extends WI.LocalScript
{
    constructor(displayName, source, {targetTypes, disabled} = {})
    {
        console.assert(typeof displayName === "string" && displayName.trim(), displayName);
        console.assert(typeof source === "string", source);
        console.assert(!targetTypes || Array.from(targetTypes).every((targetType) => targetType === WI.TargetType.Page || targetType === WI.TargetType.Worker), targetTypes);

        const target = null;
        const url = null;
        const sourceURL = `web-inspector://bootstrap-script/${encodeURIComponent(displayName)}.js`;
        super(target, url, sourceURL, WI.Script.SourceType.Program, source, {injected: true, editable: true, displayName});

        this._targetTypes = new Set(targetTypes || [WI.TargetType.Page, WI.TargetType.Worker]);
        this._disabled = !!disabled;
    }

    static create(name, source, options)
    {
        source ??= `
/*
 * ${WI.UIString("The Inspector Bootstrap Script is guaranteed to be the first script evaluated in any page, sub-frame, or dedicated worker.")}
 * ${WI.UIString("It is evaluated immediately after the global object is created, before any other content has loaded.")}
 *
 * ${WI.UIString("Modifications made here will take effect on the next load of any page or sub-frame, or the creation of any dedicated worker.")}
 * ${WI.UIString("The contents and enabled state will be preserved across Web Inspector sessions.")}
 *
 * ${WI.UIString("Some examples of ways to use this script include (but are not limited to):")}
 *  - ${WI.UIString("overriding built-in functions to log call traces or add %s statements").format(WI.unlocalizedString("`debugger`"))}
 *  - ${WI.UIString("ensuring that common debugging functions are available on every page via the Console")}
 *
 * ${WI.UIString("More information is available at <https://webkit.org/web-inspector/inspector-bootstrap-script/>.")}
 */
`.trimStart();

        return new WI.BootstrapScript(name, source, options);
    }

    // Import / Export

    static fromJSON(json)
    {
        let {name, source, targetTypes, disabled} = json;
        return new WI.BootstrapScript(name, source, {targetTypes, disabled});
    }

    toJSON(key)
    {
        let json = {
            name: this.displayName,
            source: this.content,
            targetTypes: Array.from(this._targetTypes),
            disabled: this._disabled,
        };

        if (key === WI.ObjectStore.toJSONSymbol)
            json[WI.objectStores.bootstrapScripts.keyPath] = json.name;

        return json;
    }

    // Public

    get targetTypes() { return this._targetTypes; }

    get displayURL()
    {
        return this.displayName;
    }

    get disabled()
    {
        return this._disabled;
    }

    set disabled(disabled)
    {
        disabled = !!disabled;
        if (this._disabled === disabled)
            return;

        this._disabled = disabled;
        this.dispatchEventToListeners(WI.BootstrapScript.Event.DisabledChanged);
    }

    equals(other)
    {
        console.assert(other instanceof WI.BootstrapScript || (other && typeof other === "object"), other);

        return this.displayName === (other instanceof WI.BootstrapScript ? other.displayName : other.name);
    }
};

WI.BootstrapScript.Event = {
    DisabledChanged: "bootstrap-script-disabled-changed",
};
