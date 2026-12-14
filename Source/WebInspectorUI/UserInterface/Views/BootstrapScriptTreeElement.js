/*
 * Copyright (C) 2019 Apple Inc. All rights reserved.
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

WI.BootstrapScriptTreeElement = class BootstrapScriptTreeElement extends WI.ScriptTreeElement
{
    constructor(bootstrapScript)
    {
        console.assert(bootstrapScript instanceof WI.BootstrapScript, bootstrapScript);

        super(bootstrapScript);

        this.addClassName("bootstrap");
    }

    // Protected

    onattach()
    {
        super.onattach();

        this.representedObject.addEventListener(WI.BootstrapScript.Event.DisabledChanged, this._handleDisabledChanged, this);

        this.status = document.createElement("input");
        this.status.type = "checkbox";
        this.status.checked = !this.representedObject.disabled;
        this.status.addEventListener("change", bindWeak(function(event) {
            this.representedObject.disabled = !event.target.checked;
        }, this));
    }

    ondetach()
    {
        this.representedObject.removeEventListener(WI.BootstrapScript.Event.DisabledChanged, this._handleDisabledChanged, this);

        super.ondetach();
    }

    ondelete()
    {
        WI.networkManager.removeBootstrapScript(this.representedObject);

        return true;
    }

    onspace()
    {
        this.representedObject.disabled = !this.representedObject.disabled;

        return true;
    }

    canSelectOnMouseDown(event)
    {
        if (this.status.contains(event.target))
            return false;

        return super.canSelectOnMouseDown(event);
    }

    populateContextMenu(contextMenu, event)
    {
        contextMenu.appendItem(WI.UIString("Edit Inspector Bootstrap Script\u2026"), () => {
            let popover = new WI.BootstrapScriptPopover(this);
            popover.show(this.representedObject, this.status, [WI.RectEdge.MAX_X, WI.RectEdge.MIN_X]);
        });

        let toggleEnabledString = this.representedObject.disabled ? WI.UIString("Enable Inspector Bootstrap Script") : WI.UIString("Disable Inspector Bootstrap Script");
        contextMenu.appendItem(toggleEnabledString, () => {
            this.representedObject.disabled = !this.representedObject.disabled;
        });

        contextMenu.appendItem(WI.UIString("Delete Inspector Bootstrap Script"), () => {
            WI.networkManager.removeBootstrapScript(this.representedObject);
        });

        super.populateContextMenu(contextMenu, event);
    }

    updateStatus()
    {
        // Don't call `super` as we don't want `WI.ResourceTreeElement` / `WI.SourceCodeTreeElement` / etc. to modify our status element.
    }

    // Popover delegate

    willDismissPopover(popover)
    {
        console.assert(popover instanceof WI.BootstrapScriptPopover, popover);

        let serializedData = popover.serializedData;
        if (!serializedData) {
            InspectorFrontendHost.beep();
            return;
        }

        let bootstrapScript = this.representedObject;
        if (bootstrapScript.equals(serializedData) && bootstrapScript.targetTypes.equals(serializedData.targetTypes))
            return;

        if (WI.networkManager.bootstrapScripts.some((existing) => existing !== bootstrapScript && existing.equals(serializedData))) {
            InspectorFrontendHost.beep();
            return;
        }

        let wasSelected = this.selected;

        let newBootstrapScript = WI.BootstrapScript.create(serializedData.name, bootstrapScript.content, {...serializedData, disabled: bootstrapScript.disabled});
        WI.networkManager.removeBootstrapScript(bootstrapScript);
        WI.networkManager.addBootstrapScript(newBootstrapScript);

        if (wasSelected)
            WI.showRepresentedObject(newBootstrapScript);
    }

    // Private

    _handleDisabledChanged()
    {
        this.status.checked = !this.representedObject.disabled;
    }
};
