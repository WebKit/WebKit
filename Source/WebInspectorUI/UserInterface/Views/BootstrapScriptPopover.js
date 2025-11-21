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
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

WI.BootstrapScriptPopover = class BootstrapScriptPopover extends WI.Popover
{
    constructor(delegate)
    {
        super(delegate);

        this._pagesCheckbox = null;
        this._workersCheckbox = null;

        this.windowResizeHandler = this._presentOverTargetElement.bind(this);
    }

    // Public

    get serializedData()
    {
        if (!this._targetElement)
            return null;

        let name = this._nameInput.value.trim();
        if (!name)
            return null;

        if (!this._pagesCheckbox)
            return {name, targetTypes: new Set(this._initialTargetTypes || [WI.TargetType.Page])};

        let targetTypes = new Set;
        if (this._pagesCheckbox.checked)
            targetTypes.add(WI.TargetType.Page);
        if (this._workersCheckbox.checked)
            targetTypes.add(WI.TargetType.Worker);

        return {name, targetTypes};
    }

    show(bootstrapScript, targetElement, preferredEdges)
    {
        this._targetElement = targetElement;
        this._preferredEdges = preferredEdges;
        this._initialTargetTypes = bootstrapScript?.targetTypes;

        let contentElement = document.createElement("div");
        contentElement.className = "bootstrap-script-popover-content";
        contentElement.addEventListener("keydown", bindWeak(function(event) {
            if (isEnterKey(event))
                this.dismiss();
        }, this));

        let table = contentElement.appendChild(document.createElement("table"));

        let nameRow = table.appendChild(document.createElement("tr"));
        let nameHeader = nameRow.appendChild(document.createElement("th"));
        let nameData = nameRow.appendChild(document.createElement("td"));
        let nameLabel = nameHeader.appendChild(document.createElement("label"));
        nameLabel.textContent = WI.UIString("Name");

        this._nameInput = nameData.appendChild(document.createElement("input"));
        this._nameInput.className = "editor";
        this._nameInput.id = "bootstrap-script-popover-name-input-field";
        this._nameInput.value = bootstrapScript?.displayName || "";
        this._nameInput.placeholder = bootstrapScript?.displayName || WI.UIString("Inspector Bootstrap Script");
        this._nameInput.spellcheck = false;
        nameLabel.setAttribute("for", this._nameInput.id);

        // COMPATIBILITY (macOS X.Y, iOS X.Y): Worker.setBootstrapScript did not exist yet.
        if (InspectorBackend.hasCommand("Worker.setBootstrapScript")) {
            let targetTypesRow = table.appendChild(document.createElement("tr"));

            let targetTypesHeader = targetTypesRow.appendChild(document.createElement("th"));
            targetTypesHeader.textContent = WI.UIString("For", "For @ Bootstrap Script Popover", "Checkbox label for running a bootstrap script in documents and/or workers.");

            let targetTypesData = targetTypesRow.appendChild(document.createElement("td"));

            function appendCheckbox(text, checked) {
                let checkboxLabelElement = targetTypesData.appendChild(document.createElement("label"));
                let checkbox = checkboxLabelElement.appendChild(document.createElement("input"));
                checkbox.type = "checkbox";
                checkbox.checked = checked;
                checkboxLabelElement.appendChild(document.createTextNode(text));
                return checkbox;
            }

            let targetTypes = bootstrapScript?.targetTypes;
            this._pagesCheckbox = appendCheckbox(WI.UIString("Documents", "Documents @ Bootstrap Script Popover", "Checkbox label for running a bootstrap script in documents."), !targetTypes || targetTypes.has(WI.TargetType.Page));
            this._workersCheckbox = appendCheckbox(WI.UIString("Workers", "Workers @ Bootstrap Script Popover", "Checkbox label for running a bootstrap script in dedicated workers."), !targetTypes || targetTypes.has(WI.TargetType.Worker));

            let updateCheckboxes = bindWeak(function() {
                this._pagesCheckbox.disabled = !this._workersCheckbox.checked;
                this._workersCheckbox.disabled = !this._pagesCheckbox.checked;
            }, this);
            this._pagesCheckbox.addEventListener("change", updateCheckboxes);
            this._workersCheckbox.addEventListener("change", updateCheckboxes);
            updateCheckboxes();
        }

        this.content = contentElement;
        this._presentOverTargetElement();
        this._nameInput.select();
    }

    // Private

    _presentOverTargetElement()
    {
        if (!this._targetElement)
            return;

        let targetFrame = WI.Rect.rectFromClientRect(this._targetElement.getBoundingClientRect());
        this.present(targetFrame.pad(2), this._preferredEdges);
    }
};
