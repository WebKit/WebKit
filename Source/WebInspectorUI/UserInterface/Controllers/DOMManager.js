/*
 * Copyright (C) 2009, 2010 Google Inc. All rights reserved.
 * Copyright (C) 2009 Joseph Pecoraro
 * Copyright (C) 2013 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

WI.DOMManager = class DOMManager extends WI.Object
{
    constructor()
    {
        super();

        this._idToDOMNode = {};
        this._document = null;
        this._documentPromise = null;
        this._attributeLoadNodeIds = {};
        this._restoreSelectedNodeIsAllowed = true;
        this._loadNodeAttributesTimeout = 0;
        this._inspectedNode = null;
        this._pendingInspectedNode = null;

        this._breakpointsForEventListeners = new Map;

        this._hasRequestedDocument = false;
        this._pendingDocumentRequestCallbacks = null;

        this._frameTargetDOMData = new Map;
        this._unsplicedFrameDocuments = [];
        this._frameOwnerElementsByFrameKey = new Multimap;
        this._pendingFrameNodeInspection = null;
        this._pendingInspectedFrameNode = null;
        this._frameOwnerRequestedDocuments = new WeakSet;

        this._activeSearches = new Map;

        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.DisabledStateDidChange, this._handleEventBreakpointDisabledStateChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.ConditionDidChange, this._handleEventBreakpointEditablePropertyChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.IgnoreCountDidChange, this._handleEventBreakpointEditablePropertyChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.AutoContinueDidChange, this._handleEventBreakpointEditablePropertyChanged, this);
        WI.EventBreakpoint.addEventListener(WI.Breakpoint.Event.ActionsDidChange, this._handleEventBreakpointActionsChanged, this);

        WI.Frame.addEventListener(WI.Frame.Event.MainResourceDidChange, this._mainResourceDidChange, this);
        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, this._handleTargetRemoved, this);
    }

    // Target

    initializeTarget(target)
    {
        if (!target.hasDomain("DOM"))
            return;

        if (target instanceof WI.FrameTarget) {
            // A new target starts with $0 unset, so clear it like setInspectedNode() does for the other targets. Skip
            // a destroyed node, as a navigation destroys the old nodes and resets $0 to undefined. This isn't done on
            // a document update, which can arrive after that reset but before the old nodes are destroyed.
            let inspectedNode = this._inspectedNode;
            if (inspectedNode && !inspectedNode.destroyed && (inspectedNode.owningTarget || WI.assumingMainTarget()) !== target && target.hasCommand("DOM.clearInspectedNode"))
                target.DOMAgent.clearInspectedNode();

            this._initializeFrameTarget(target);
            return;
        }

        // This currently uses a setTimeout since it doesn't need to happen immediately, and DOMManager uses the
        // global DOMAgent to request the document, so we want to make sure we've transitioned the global agents
        // to this target if necessary.
        setTimeout(() => {
            this.ensureDocument();
        });

        if (WI.engineeringSettingsAllowed()) {
            if (DOMManager.supportsEditingUserAgentShadowTrees({target}))
                target.DOMAgent.setAllowEditingUserAgentShadowTrees(WI.settings.engineeringAllowEditingUserAgentShadowTrees.value);
        }
    }

    _initializeFrameTarget(target)
    {
        console.assert(target instanceof WI.FrameTarget);

        // The main frame and frames in its process also have frame targets, whose documents are already in the page
        // tree, so this builds a duplicate tree that never splices in. pushNodeToFrontend() and Canvas resolve their
        // nodes to the page tree's copy (see resolveNodeForIdInFrameTarget()). Other callers of
        // nodeForIdInFrameTarget(), such as the Layout and Media timeline records, still keep nodes of this duplicate
        // tree, which inspectElement() resolves to the page tree's copy when they are revealed.

        let data = {document: null, target: target, attributeLoadNodeIds: {}, loadNodeAttributesTimeout: 0};
        this._frameTargetDOMData.set(target, data);

        if (this._inspectModeEnabled && target.hasCommand("DOM.setInspectModeEnabled"))
            this._setInspectModeEnabledForTarget(target, true, WI.DOMManager.buildHighlightConfigs());

        target.DOMAgent.getDocument((error, root) => {
            // Superseded by a newer request or by the target's removal, so this reply's node ids are dead.
            if (this._frameTargetDOMData.get(target) !== data)
                return;

            if (error) {
                console.assert(target.isDestroyed, error);
                return;
            }

            let doc = new WI.DOMNode(this, null, false, root, {frameTarget: target});

            data.document = doc;

            // Splice the frame document into the page DOM tree as the
            // contentDocument of the matching iframe element.
            this._spliceFrameDocumentIntoPageTree(doc);

            this.dispatchEventToListeners(WI.DOMManager.Event.FrameDocumentAvailable, {target, document: doc});
        });
    }

    _spliceFrameDocumentIntoPageTree(frameDocument)
    {
        if (!frameDocument?.frameIdentifier)
            return;

        if (this._trySpliceFrameDocumentIntoNode(frameDocument)) {
            this._trySpliceUnsplicedFrameDocuments();
            return;
        }

        // The owner element may not have arrived yet, or may not exist at all: the main frame has
        // none, so under Site Isolation at least one document stays pending for good. Do not search
        // the page tree from here to find one — that delivers nodes nothing asked for, along with
        // whatever other agents attach to them, such as CSS layout flags.
        this._unsplicedFrameDocuments.push(frameDocument);
    }

    // The hosting process in a frame ID can be stale. The FrameIdentifier is globally unique.
    static frameKeyForFrameIdentifier(frameIdentifier)
    {
        let match = /^frame-\d+\.(\d+)$/.exec(frameIdentifier);
        return match ? match[1] : frameIdentifier;
    }

    _registerFrameOwnerElement(node)
    {
        this._frameOwnerElementsByFrameKey.add(DOMManager.frameKeyForFrameIdentifier(node.contentFrameIdentifier), node);
    }

    _unregisterFrameOwnerElement(node)
    {
        if (node.contentFrameIdentifier)
            this._frameOwnerElementsByFrameKey.delete(DOMManager.frameKeyForFrameIdentifier(node.contentFrameIdentifier), node);
    }

    _willDestroyFrameOwnerElement(node)
    {
        this._unregisterFrameOwnerElement(node);

        let contentDocument = node._contentDocument;
        if (contentDocument && this._isSplicedFrameDocument(contentDocument))
            this._unspliceFrameDocument(contentDocument);
    }

    _trySpliceFrameDocumentIntoNode(frameDocument)
    {
        let ownerElements = this._frameOwnerElementsByFrameKey.get(DOMManager.frameKeyForFrameIdentifier(frameDocument.frameIdentifier));
        if (!ownerElements)
            return false;

        for (let node of ownerElements) {
            if (!this.isNodeInPageTree(node))
                continue;

            let inlineDocument = node._contentDocument;
            if (inlineDocument) {
                if (!node.owningTarget || this._isSplicedFrameDocument(inlineDocument))
                    continue;

                node._contentDocument = null;
                node._children = [];
                inlineDocument.parentNode = null;
                this._frameTargetUnbind(inlineDocument);
                inlineDocument.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent: node});
            }

            node._contentDocument = frameDocument;
            frameDocument.parentNode = node;
            node._children = [frameDocument];
            node._renumber();

            node.dispatchEventToListeners(WI.DOMNode.Event.ChildNodeCountUpdated);
            frameDocument.dispatchEventToListeners(WI.DOMNode.Event.Inserted);
            return true;
        }

        return false;
    }

    _isSplicedFrameDocument(node)
    {
        return !!node.owningTarget && !!node.parentNode && this.frameTargetDocumentForTarget(node.owningTarget) === node;
    }

    _unspliceFrameDocument(frameDocument)
    {
        let ownerElement = frameDocument.parentNode;
        if (ownerElement) {
            ownerElement._contentDocument = null;
            if (ownerElement._children)
                ownerElement._children = ownerElement._children.filter((child) => child !== frameDocument);
            frameDocument.parentNode = null;
            delete frameDocument.index;
            frameDocument._nextSibling = null;
            frameDocument._previousSibling = null;
        }

        if (!this._unsplicedFrameDocuments.includes(frameDocument))
            this._unsplicedFrameDocuments.push(frameDocument);
    }

    _unspliceFrameDocumentsUnder(shouldUnsplice)
    {
        for (let {document} of this._frameTargetDOMData.values()) {
            if (document?.parentNode && shouldUnsplice(document.parentNode))
                this._unspliceFrameDocument(document);
        }
    }

    _rootNodeOf(node)
    {
        let root = node;
        while (root.parentNode)
            root = root.parentNode;
        return root;
    }

    isNodeInPageTree(node)
    {
        return !!node && !node.destroyed && !!this._document && this._rootNodeOf(node) === this._document;
    }

    async ensureNodeInPageTree(node)
    {
        console.assert(node instanceof WI.DOMNode, node);
        if (!node || node.destroyed)
            return false;

        if (!this._document) {
            if (!await this.requestDocument())
                return false;
        }

        if (node.destroyed)
            return false;

        let requestedDocuments = new Set;
        let topDocument = this._rootNodeOf(node);
        while (topDocument !== this._document) {
            if (node.destroyed || requestedDocuments.has(topDocument) || !topDocument.frameIdentifier)
                return false;
            requestedDocuments.add(topDocument);

            // The owner's events arrive before the reply, so a splice below it has already happened.
            let frameId = topDocument.frameIdentifier;
            let owner = null;
            let pageTarget = WI.assumingMainTarget();
            if (pageTarget && !pageTarget.isDestroyed && pageTarget.hasCommand("DOM.requestFrameOwner")) {
                let result = await this._invokeOnTarget(pageTarget, pageTarget.DOMAgent.requestFrameOwner.invoke({frameId}));
                if (result)
                    owner = this.nodeForId(result.nodeId);
            }
            if (!owner) {
                let result = await this._requestFrameOwnerFromFrameTargets(frameId);
                if (result)
                    owner = this.nodeForIdInFrameTarget(result.ownerNodeId, result.target);
            }
            if (!owner || node.destroyed)
                return false;

            topDocument = this._rootNodeOf(owner);
        }

        return this.isNodeInPageTree(node);
    }

    async _invokeOnTarget(target, promise)
    {
        if (!target || target.isDestroyed)
            return null;

        // Commands to a destroyed target never settle.
        let targetRemoved = Promise.withResolvers();
        let handleTargetRemoved = (event) => {
            if (event.data.target === target)
                targetRemoved.resolve(null);
        };

        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved);
        try {
            return await Promise.race([promise.catch(() => null), targetRemoved.promise]);
        } finally {
            WI.targetManager.removeEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved);
        }
    }

    async _pageTreeNodeForFrameTargetNode(node)
    {
        let target = node?.owningTarget;
        let frameDocument = target ? this.frameTargetDocumentForTarget(target) : null;
        if (!frameDocument || frameDocument.parentNode)
            return null;

        let frameTreePath = [];
        for (let current = node; current !== frameDocument; current = current.parentNode) {
            if (!current.parentNode)
                return null;
            frameTreePath.push(current);
        }

        let pageTreeNode = await this._pageTreeDocumentForFrameDocument(frameDocument);
        while (pageTreeNode && frameTreePath.length)
            pageTreeNode = await this._pageTreeChildMatchingFrameTreeNode(pageTreeNode, frameTreePath.pop());
        return pageTreeNode;
    }

    async _pageTreeDocumentForFrameDocument(frameDocument)
    {
        let frameIdentifier = frameDocument.frameIdentifier;
        let pageTarget = WI.pageTarget;
        if (!frameIdentifier || !pageTarget?.hasDomain("DOM"))
            return null;

        let pageDocument = await this.requestDocument();
        if (!pageDocument || frameDocument.destroyed || frameDocument.parentNode)
            return null;

        let frameKey = DOMManager.frameKeyForFrameIdentifier(frameIdentifier);
        let mainFrameIdentifier = pageDocument.frameIdentifier || WI.networkManager.mainFrame?.id;
        if (mainFrameIdentifier && DOMManager.frameKeyForFrameIdentifier(mainFrameIdentifier) === frameKey)
            return pageDocument;

        for (let ownerElement of this._frameOwnerElementsByFrameKey.get(frameKey) ?? []) {
            if (!this.isNodeInPageTree(ownerElement))
                continue;
            let contentDocument = ownerElement.contentDocument;
            return contentDocument && !contentDocument.owningTarget ? contentDocument : null;
        }

        if (!pageTarget.hasCommand("DOM.requestFrameOwner") || pageTarget.isDestroyed)
            return null;

        let result = await pageTarget.DOMAgent.requestFrameOwner.invoke({frameId: frameIdentifier}).catch(() => null);
        if (frameDocument.destroyed || frameDocument.parentNode)
            return null;
        let ownerElement = result ? this.nodeForId(result.nodeId) : null;
        if (!ownerElement || !this.isNodeInPageTree(ownerElement))
            return null;

        let contentDocument = ownerElement.contentDocument;
        return contentDocument && !contentDocument.owningTarget ? contentDocument : null;
    }

    async _pageTreeChildMatchingFrameTreeNode(pageTreeParent, frameTreeNode)
    {
        let frameTreeParent = frameTreeNode.parentNode;
        if (!frameTreeParent || frameTreeNode.destroyed || pageTreeParent.destroyed)
            return null;

        let pageTreeNode = null;
        let shadowRootIndex = frameTreeParent.shadowRoots().indexOf(frameTreeNode);
        if (shadowRootIndex !== -1)
            pageTreeNode = pageTreeParent.shadowRoots()[shadowRootIndex];
        else if (frameTreeNode === frameTreeParent.templateContent())
            pageTreeNode = pageTreeParent.templateContent();
        else if (frameTreeNode.isPseudoElement())
            pageTreeNode = pageTreeParent.pseudoElements().get(frameTreeNode.pseudoType());
        else if (frameTreeParent.children?.[frameTreeNode.index] === frameTreeNode) {
            if (!pageTreeParent.children) {
                let target = pageTreeParent.owningTarget || WI.assumingMainTarget();
                if (!target || target.isDestroyed)
                    return null;
                await target.DOMAgent.requestChildNodes.invoke({nodeId: pageTreeParent.backendNodeId}).catch(() => {});
            }

            // Each tree is updated by its own agent, so one may not have seen a mutation yet.
            if (!frameTreeNode.destroyed && frameTreeParent.children?.[frameTreeNode.index] === frameTreeNode && pageTreeParent.children?.length === frameTreeParent.children.length)
                pageTreeNode = pageTreeParent.children[frameTreeNode.index];
        }

        if (!pageTreeNode || pageTreeNode.destroyed || pageTreeNode.nodeType() !== frameTreeNode.nodeType() || pageTreeNode.nodeName() !== frameTreeNode.nodeName())
            return null;
        return pageTreeNode;
    }

    // A node inspected in a frame target can arrive before its frame document is spliced into the page tree.
    // Hold it until the owner elements above it have been requested, hop by hop, from the targets that
    // hold them; each owner that arrives splices the document below it and continues from there.
    _revealPendingInspectedFrameNode()
    {
        let node = this._pendingInspectedFrameNode;
        if (!node)
            return;

        if (node.destroyed) {
            this._pendingFrameNodeInspection = null;
            this._pendingInspectedFrameNode = null;
            return;
        }

        if (!this._document) {
            let inspection = this._pendingFrameNodeInspection;
            this.requestDocument((document) => {
                if (this._pendingFrameNodeInspection !== inspection)
                    return;
                // Without a page document there is no tree to connect the node to; reveal it as is.
                if (document)
                    this._revealPendingInspectedFrameNode();
                else
                    this._dispatchPendingInspectedFrameNode();
            });
            return;
        }

        let root = this._rootNodeOf(node);
        if (root === this._document)
            this._dispatchPendingInspectedFrameNode();
        else
            this._requestFrameOwner(root);
    }

    _dispatchPendingInspectedFrameNode()
    {
        let node = this._pendingInspectedFrameNode;
        if (!node)
            return;

        let initiatorHint = this._pendingFrameNodeInspection?.initiatorHint;
        this._pendingFrameNodeInspection = null;
        this._pendingInspectedFrameNode = null;
        if (!node.destroyed)
            this.dispatchEventToListeners(WI.DOMManager.Event.DOMNodeWasInspected, {node, initiatorHint});
    }

    _requestFrameOwner(frameDocument)
    {
        if (this._frameOwnerRequestedDocuments.has(frameDocument))
            return;
        this._frameOwnerRequestedDocuments.add(frameDocument);

        // Without the owner the node cannot be connected to the page tree; reveal it as is.
        let inspection = this._pendingFrameNodeInspection;
        let revealAsIs = () => {
            if (this._pendingFrameNodeInspection === inspection && this._pendingInspectedFrameNode)
                this._dispatchPendingInspectedFrameNode();
        };

        let frameIdentifier = frameDocument.frameIdentifier;
        if (!frameIdentifier) {
            revealAsIs();
            return;
        }

        // The owner's events arrive before this reply, so a splice below it has already happened.
        let didReceiveOwner = (target, ownerNodeId) => {
            if (this._pendingFrameNodeInspection !== inspection || !this._pendingInspectedFrameNode)
                return;

            // An owner that is already in the page tree would have connected the node when it arrived, so the
            // node is still pending only because the splice did not happen.
            let owner = this.nodeForIdInTarget(ownerNodeId, target);
            if (!owner || owner.destroyed || this.isNodeInPageTree(owner)) {
                revealAsIs();
                return;
            }

            // The owner sits in another frame document that is not spliced yet, so that document needs its owner next.
            let ownerRoot = this._rootNodeOf(owner);
            if (this._frameOwnerRequestedDocuments.has(ownerRoot)) {
                revealAsIs();
                return;
            }
            this._requestFrameOwner(ownerRoot);
        };

        // The page target covers the owners of every frame whose parent lives in the main frame's process.
        // It fails for the others, which only the parent frame's own target can push.
        this._requestFrameOwnerFromTarget(WI.mainTarget, frameIdentifier, (error, ownerNodeId) => {
            if (!error) {
                didReceiveOwner(WI.mainTarget, ownerNodeId);
                return;
            }

            this._requestFrameOwnerFromFrameTargets(frameIdentifier).then((result) => {
                if (result)
                    didReceiveOwner(result.target, result.ownerNodeId);
                else
                    revealAsIs();
            });
        });
    }

    async _requestFrameOwnerFromFrameTargets(frameIdentifier)
    {
        let mainFrameIdentifier = WI.networkManager.mainFrame?.id;
        let targets = Array.from(this._frameTargetDOMData.keys()).filter((target) => {
            if (target.isProvisional || !target.hasCommand("DOM.requestFrameOwner"))
                return false;
            return !mainFrameIdentifier || target.executionContext?.frameId !== mainFrameIdentifier;
        });
        if (!targets.length)
            return null;

        let targetRemovedPromises = new Map;
        for (let target of targets)
            targetRemovedPromises.set(target, Promise.withResolvers());

        let handleTargetRemoved = (event) => {
            targetRemovedPromises.get(event.data.target)?.resolve(null);
        };

        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved, this);

        try {
            let results = await Promise.all(targets.map(async (target) => {
                let result = await Promise.race([target.DOMAgent.requestFrameOwner.invoke({frameId: frameIdentifier}).catch(() => null), targetRemovedPromises.get(target).promise]);
                return result ? {target, ownerNodeId: result.nodeId} : null;
            }));
            return results.find(Boolean) || null;
        } finally {
            WI.targetManager.removeEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved, this);
        }
    }

    _requestFrameOwnerFromTarget(target, frameIdentifier, callback)
    {
        // A backend with frame targets can predate DOM.requestFrameOwner.
        if (!target.hasCommand("DOM.requestFrameOwner")) {
            callback("DOM.requestFrameOwner is not supported");
            return;
        }
        target.DOMAgent.requestFrameOwner(frameIdentifier, callback);
    }

    _trySpliceUnsplicedFrameDocuments()
    {
        let didSplice = true;
        while (didSplice && this._unsplicedFrameDocuments.length) {
            didSplice = false;
            this._unsplicedFrameDocuments = this._unsplicedFrameDocuments.filter((doc) => {
                if (doc._destroyed)
                    return false;
                if (!this._trySpliceFrameDocumentIntoNode(doc))
                    return true;
                didSplice = true;
                return false;
            });
        }

        this._revealPendingInspectedFrameNode();
    }

    _handleTargetRemoved(event)
    {
        let {target} = event.data;
        if (target instanceof WI.FrameTarget)
            this._cleanupFrameTarget(target);
    }

    _cleanupFrameTarget(target)
    {
        let data = this._frameTargetDOMData.get(target);
        if (!data)
            return;

        if (data.loadNodeAttributesTimeout) {
            clearTimeout(data.loadNodeAttributesTimeout);
            data.loadNodeAttributesTimeout = 0;
        }

        let frameDocument = data.document;
        if (frameDocument && frameDocument.parentNode) {
            let iframeElement = frameDocument.parentNode;
            iframeElement._contentDocument = null;
            if (iframeElement._children && iframeElement._children.includes(frameDocument))
                iframeElement._children = iframeElement._children.filter((child) => child !== frameDocument);
            frameDocument.parentNode = null;
            delete frameDocument.index;
            frameDocument._nextSibling = null;
            frameDocument._previousSibling = null;
            frameDocument.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent: iframeElement});
            iframeElement.dispatchEventToListeners(WI.DOMNode.Event.ChildNodeCountUpdated);
        }

        this._unsplicedFrameDocuments = this._unsplicedFrameDocuments.filter((doc) => doc !== frameDocument);

        this._unspliceFrameDocumentsUnder((ownerElement) => ownerElement.owningTarget === target);

        for (let [id, node] of Object.entries(this._idToDOMNode)) {
            if (node.owningTarget !== target)
                continue;
            node.markDestroyed();
            this._unregisterFrameOwnerElement(node);
            delete this._idToDOMNode[id];
        }

        this._frameTargetDOMData.delete(target);

        // The frame agent forgets its listener ids along with its document.
        for (let breakpoint of this.eventListenerBreakpoints) {
            if (breakpoint.eventListener.owningTarget === target)
                this.removeBreakpointForEventListener(breakpoint.eventListener);
        }

        this._trySpliceUnsplicedFrameDocuments();
    }

    frameTargetDocumentForTarget(target)
    {
        let data = this._frameTargetDOMData.get(target);
        return data ? data.document : null;
    }

    isNodeInFrameTargetDocument(node, target)
    {
        let frameDocument = this.frameTargetDocumentForTarget(target);
        for (let ancestor = node; ancestor; ancestor = ancestor.parentNode) {
            if (ancestor === frameDocument)
                return true;
            if (ancestor.nodeType() === Node.DOCUMENT_NODE || ancestor.parentNode?.templateContent() === ancestor)
                return false;
        }
        return false;
    }

    nodeForIdInFrameTarget(nodeId, target)
    {
        return this._idToDOMNode[DOMManager.keyForNodeId(nodeId, target)] || null;
    }

    nodeForIdInTarget(nodeId, target)
    {
        if (target instanceof WI.FrameTarget)
            return this.nodeForIdInFrameTarget(nodeId, target);
        return this.nodeForId(nodeId);
    }

    async resolveNodeForIdInFrameTarget(nodeId, target)
    {
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        try {
            return (await this._pageTreeNodeForFrameTargetNode(node)) || node;
        } catch (error) {
            WI.reportInternalError(error);
            return node;
        }
    }

    async resolveNodeForIdInTarget(nodeId, target)
    {
        if (target instanceof WI.FrameTarget)
            return this.resolveNodeForIdInFrameTarget(nodeId, target);
        return this.nodeForId(nodeId);
    }

    _frameTargetSetChildNodes(target, parentId, payloads)
    {
        if (!parentId && payloads.length) {
            new WI.DOMNode(this, null, false, payloads[0], {frameTarget: target});
            return;
        }

        let parent = this.nodeForIdInFrameTarget(parentId, target);
        if (!parent || parent._contentDocument)
            return;

        if (parent.children) {
            for (let node of parent.children)
                node.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent});
        }

        parent._setChildrenPayload(payloads);

        for (let node of parent.children)
            node.dispatchEventToListeners(WI.DOMNode.Event.Inserted);

        // New iframe elements may have been loaded — try to splice pending frame documents.
        this._trySpliceUnsplicedFrameDocuments();
    }

    _frameTargetDocumentUpdated(target)
    {
        this._cleanupFrameTarget(target);
        this._initializeFrameTarget(target);
    }

    _frameTargetUnbind(node)
    {
        node.markDestroyed();
        this._unregisterFrameOwnerElement(node);
        delete this._idToDOMNode[node.id];

        for (let child of node.children ?? []) {
            if (this._isSplicedFrameDocument(child))
                this._unspliceFrameDocument(child);
            else
                this._frameTargetUnbind(child);
        }
        let templateContent = node.templateContent();
        if (templateContent)
            this._frameTargetUnbind(templateContent);
        for (let pseudoElement of node.pseudoElements().values())
            this._frameTargetUnbind(pseudoElement);
        if (node._shadowRoots) {
            for (let shadowRoot of node._shadowRoots)
                this._frameTargetUnbind(shadowRoot);
        }
    }

    _frameTargetAttributeModified(target, nodeId, name, value)
    {
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        if (!node)
            return;

        node._setAttribute(name, value);
        node.dispatchEventToListeners(WI.DOMNode.Event.AttributeModified, {name});
    }

    _frameTargetAttributeRemoved(target, nodeId, name)
    {
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        if (!node)
            return;

        node._removeAttribute(name);
        node.dispatchEventToListeners(WI.DOMNode.Event.AttributeRemoved, {name});
    }

    _frameTargetInlineStyleInvalidated(target, nodeIds)
    {
        let data = this._frameTargetDOMData.get(target);
        if (!data)
            return;

        // Batch the DOM.getAttributes calls so they run at most once per tick, mirroring the
        // page-target `_inlineStyleInvalidated`.
        for (let nodeId of nodeIds)
            data.attributeLoadNodeIds[nodeId] = true;
        if (data.loadNodeAttributesTimeout)
            return;
        data.loadNodeAttributesTimeout = setTimeout(this._loadFrameTargetNodeAttributes.bind(this, target), 0);
    }

    _loadFrameTargetNodeAttributes(target)
    {
        let data = this._frameTargetDOMData.get(target);
        if (!data)
            return;

        data.loadNodeAttributesTimeout = 0;

        let nodeIds = data.attributeLoadNodeIds;
        data.attributeLoadNodeIds = {};

        for (let nodeId in nodeIds) {
            if (!this.nodeForIdInFrameTarget(nodeId, target))
                continue;

            let nodeIdAsNumber = parseInt(nodeId);
            target.DOMAgent.getAttributes(nodeIdAsNumber, (error, attributes) => {
                if (error || !attributes)
                    return;

                let node = this.nodeForIdInFrameTarget(nodeId, target);
                if (!node)
                    return;

                node._setAttributesPayload(attributes);
                node.dispatchEventToListeners(WI.DOMNode.Event.AttributeModified, {name: "style"});
            });
        }
    }

    _frameTargetCharacterDataModified(target, nodeId, newValue)
    {
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        if (!node)
            return;

        node._nodeValue = newValue;
        node.dispatchEventToListeners(WI.DOMNode.Event.CharacterDataModified);
    }

    _frameTargetChildNodeCountUpdated(target, nodeId, newValue)
    {
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        if (!node)
            return;

        node.childNodeCount = newValue;
        node.dispatchEventToListeners(WI.DOMNode.Event.ChildNodeCountUpdated);
    }

    _frameTargetChildNodeInserted(target, parentId, prevId, payload)
    {
        let parent = this.nodeForIdInFrameTarget(parentId, target);
        if (!parent)
            return;

        let prev = prevId ? this.nodeForIdInFrameTarget(prevId, target) : null;
        let node = parent._insertChild(prev, payload);
        this._idToDOMNode[node.id] = node;
        node.dispatchEventToListeners(WI.DOMNode.Event.Inserted);

        // A new iframe element may have been inserted — try to splice pending frame documents.
        this._trySpliceUnsplicedFrameDocuments();
    }

    _frameTargetChildNodeRemoved(target, parentId, nodeId)
    {
        let parent = this.nodeForIdInFrameTarget(parentId, target);
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        if (!parent || !node)
            return;

        parent._removeChild(node);
        this._frameTargetUnbind(node);
        node.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent});
    }

    _frameTargetShadowRootPushed(target, hostId, payload)
    {
        let host = this.nodeForIdInFrameTarget(hostId, target);
        if (!host)
            return;

        // Insert as a child with no previous sibling, mirroring the page path's
        // `_childNodeInserted(hostId, 0, root)`; `_insertChild` scopes the node to this target.
        let node = host._insertChild(null, payload);
        this._idToDOMNode[node.id] = node;
        node.dispatchEventToListeners(WI.DOMNode.Event.Inserted);

        // A shadow subtree may contain an iframe element.
        this._trySpliceUnsplicedFrameDocuments();
    }

    _frameTargetShadowRootPopped(target, hostId, rootId)
    {
        let host = this.nodeForIdInFrameTarget(hostId, target);
        let root = this.nodeForIdInFrameTarget(rootId, target);
        if (!host || !root)
            return;

        host._removeChild(root);
        this._frameTargetUnbind(root);
        root.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent: host});
    }

    _frameTargetWillDestroyDOMNode(target, nodeId)
    {
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        if (!node)
            return;

        node.markDestroyed();
        this._willDestroyFrameOwnerElement(node);
        delete this._idToDOMNode[node.id];
        node.dispatchEventToListeners(WI.DOMNode.Event.Removed);
    }

    _frameTargetCustomElementStateChanged(target, nodeId, newState)
    {
        let node = this.nodeForIdInFrameTarget(nodeId, target);
        if (!node)
            return;

        node._customElementState = newState;
        node.dispatchEventToListeners(WI.DOMNode.Event.CustomElementStateChanged);
    }

    _frameTargetPseudoElementAdded(target, parentId, pseudoElement)
    {
        let parent = this.nodeForIdInFrameTarget(parentId, target);
        if (!parent)
            return;

        let node = new WI.DOMNode(this, parent.ownerDocument, false, pseudoElement, {frameTarget: target});
        node.parentNode = parent;
        this._idToDOMNode[node.id] = node;
        console.assert(!parent.pseudoElements().get(node.pseudoType()));
        parent.pseudoElements().set(node.pseudoType(), node);
        node.dispatchEventToListeners(WI.DOMNode.Event.Inserted);
    }

    _frameTargetPseudoElementRemoved(target, parentId, pseudoElementId)
    {
        let pseudoElement = this.nodeForIdInFrameTarget(pseudoElementId, target);
        if (!pseudoElement)
            return;

        let parent = pseudoElement.parentNode;
        console.assert(parent);
        console.assert(parent.id === DOMManager.keyForNodeId(parentId, target));
        if (!parent)
            return;

        parent._removeChild(pseudoElement);
        this._frameTargetUnbind(pseudoElement);
        pseudoElement.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent});
    }

    transitionPageTarget()
    {
        this._documentUpdated();
    }

    // Static

    static keyForNodeId(rawNodeId, target)
    {
        // A node id is only unique within the agent that issued it, so frame-target nodes are keyed
        // by their target as well. Page-target ids are already unique and are used as-is.
        if (target instanceof WI.FrameTarget)
            return `${target.identifier}:${rawNodeId}`;
        return rawNodeId;
    }

    static buildHighlightConfigs(mode)
    {
        mode = mode || "all";

        let commandArguments = {
            highlightConfig: {showInfo: mode === "all"},
        };

        if (mode === "all" || mode === "content")
            commandArguments.highlightConfig.contentColor = {r: 111, g: 168, b: 220, a: 0.66};

        if (mode === "all" || mode === "padding")
            commandArguments.highlightConfig.paddingColor = {r: 147, g: 196, b: 125, a: 0.66};

        if (mode === "all" || mode === "border")
            commandArguments.highlightConfig.borderColor = {r: 255, g: 229, b: 153, a: 0.66};

        if (mode === "all" || mode === "margin")
            commandArguments.highlightConfig.marginColor = {r: 246, g: 178, b: 107, a: 0.66};

        if (WI.settings.showGridOverlayDuringElementSelection.value) {
            commandArguments.gridOverlayConfig = {
                gridColor: WI.DOMNode.defaultLayoutOverlayColor.toProtocol(),
                showLineNames: WI.settings.gridOverlayShowLineNames.value,
                showLineNumbers: WI.settings.gridOverlayShowLineNumbers.value,
                showExtendedGridLines: WI.settings.gridOverlayShowExtendedGridLines.value,
                showTrackSizes: WI.settings.gridOverlayShowTrackSizes.value,
                showAreaNames: WI.settings.gridOverlayShowAreaNames.value,
                showOrderNumbers: WI.settings.gridOverlayShowOrderNumbers.value,
            };
        }

        if (WI.settings.showFlexOverlayDuringElementSelection.value) {
            commandArguments.flexOverlayConfig = {
                flexColor: WI.DOMNode.defaultLayoutOverlayColor.toProtocol(),
                showOrderNumbers: WI.settings.flexOverlayShowOrderNumbers.value,
            };
        }

        if (WI.settings.showRulersDuringElementSelection.value)
            commandArguments.showRulers = true;

        return commandArguments;
    }

    static wrapClientCallback(callback)
    {
        if (!callback)
            return null;

        return function(error, result) {
            if (error)
                WI.reportInternalError(error);
            callback(error ? null : result);
        };
    }

    static supportsEventListenerBreakpoints()
    {
        return InspectorBackend.hasCommand("DOM.setBreakpointForEventListener")
            && InspectorBackend.hasCommand("DOM.removeBreakpointForEventListener");
    }

    static supportsEventListenerBreakpointConfiguration()
    {
        // COMPATIBILITY (iOS 14): DOM.setBreakpointForEventListener did not have an "options" parameter yet.
        return InspectorBackend.hasCommand("DOM.setBreakpointForEventListener", "options");
    }

    static supportsBreakpointForEventListener(eventListener)
    {
        if (!DOMManager.supportsEventListenerBreakpoints())
            return false;

        let target = eventListener.owningTarget;
        if (!target)
            return true;

        // COMPATIBILITY (macOS 27.3, iOS 27.3): DOM.setBreakpointForEventListener was not supported on frame targets.
        if (!target.hasCommand("DOM.setBreakpointForEventListener"))
            return false;

        // Matches FrameDOMAgent::setBreakpointForEventListener.
        let node = eventListener.onWindow ? eventListener.windowNode : eventListener.node;
        return !!node && WI.domManager.isNodeInFrameTargetDocument(node, target);
    }

    static scriptForEventListener(eventListener)
    {
        // Resolve a listener's script on its owning target, using the main-frame fallback for listeners
        // delivered on the page target, as with stack traces delivered on that target.
        // FIXME: <https://webkit.org/b/326433> Resolve handler scripts owned by frame targets of other processes.
        let target = eventListener.owningTarget || WI.assumingMainTarget();
        return WI.debuggerManager.scriptForStackTraceIdentifier(eventListener.location.scriptId, target, {deliveredOnTarget: true});
    }

    static supportsEditingUserAgentShadowTrees({frontendOnly, target} = {})
    {
        target = target || InspectorBackend;
        return WI.settings.engineeringAllowEditingUserAgentShadowTrees.value
            && (frontendOnly || target.hasCommand("DOM.setAllowEditingUserAgentShadowTrees"));

    }

    // Public

    get inspectedNode() { return this._inspectedNode; }

    get eventListenerBreakpoints()
    {
        return Array.from(this._breakpointsForEventListeners.values());
    }

    *attachedNodes({filter} = {})
    {
        if (!this._document)
            return;

        filter ??= (node) => true;

        // Traverse the node tree in the same order items would appear if the entire tree were expanded in order to
        // provide a predictable order for the results.
        let currentBranch = [this._document];
        while (currentBranch.length) {
            let currentNode = currentBranch.at(-1);

            if (filter(currentNode))
                yield currentNode;

            // The `::before` pseudo element is the first child of any node.
            let beforePseudoElement = currentNode.beforePseudoElement();
            if (beforePseudoElement && filter(beforePseudoElement))
                yield beforePseudoElement;

            let firstChild = currentNode.children?.[0];
            if (firstChild) {
                currentBranch.push(firstChild);
                continue;
            }

            while (currentBranch.length) {
                let parent = currentBranch.pop();

                // The `::after` pseudo element is the last child of any node.
                let parentAfterPseudoElement = parent.afterPseudoElement();
                if (parentAfterPseudoElement && filter(parentAfterPseudoElement))
                    yield parentAfterPseudoElement;

                if (parent.nextSibling) {
                    currentBranch.push(parent.nextSibling);
                    break;
                }
            }
        }
    }

    requestDocument(callback)
    {
        if (typeof callback !== "function")
            return this._requestDocumentWithPromise();

        this._requestDocumentWithCallback(callback);
    }

    ensureDocument()
    {
        this.requestDocument(function(){});
    }

    pushNodeToFrontend(objectId, callback, target)
    {
        target ||= WI.assumingMainTarget();

        // `DOM.requestNode` answers an id in the responding agent's own id space, but callers look the
        // node up in the manager-wide map, so hand back the id of the resolved node instead.
        if (callback) {
            let clientCallback = callback;
            callback = (rawNodeId) => {
                if (!rawNodeId || !(target instanceof WI.FrameTarget)) {
                    clientCallback(rawNodeId);
                    return;
                }

                this.resolveNodeForIdInFrameTarget(rawNodeId, target).then((node) => {
                    clientCallback(node ? node.id : DOMManager.keyForNodeId(rawNodeId, target));
                });
            };
        }

        let callbackWrapper = DOMManager.wrapClientCallback(callback);
        let dispatch = () => target.DOMAgent.requestNode(objectId, callbackWrapper);

        if (target instanceof WI.FrameTarget) {
            let frameData = this._frameTargetDOMData.get(target);
            if (target.isDestroyed || !frameData) {
                callback?.(0);
                return;
            }
            if (frameData.document) {
                dispatch();
                return;
            }
            let cleanup = () => {
                this.removeEventListener(WI.DOMManager.Event.FrameDocumentAvailable, handleDocumentAvailable);
                WI.targetManager.removeEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved);
            };
            let handleDocumentAvailable = (event) => {
                if (event.data.target !== target)
                    return;
                cleanup();
                dispatch();
            };
            let handleTargetRemoved = (event) => {
                if (event.data.target !== target)
                    return;
                cleanup();
                callback?.(0);
            };
            this.addEventListener(WI.DOMManager.Event.FrameDocumentAvailable, handleDocumentAvailable);
            WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved);
            return;
        }

        this._dispatchWhenDocumentAvailable((wrapper) => {
            target.DOMAgent.requestNode(objectId, wrapper);
        }, callback);
    }

    pushNodeByPathToFrontend(path, callback)
    {
        let promise = this._pushNodeByPathToFrontend(path);
        if (callback) {
            promise.then(callback);
            return;
        }
        return promise;
    }

    static _splitNodePathByFrameBoundaries(path)
    {
        if (!path)
            return [];

        let tokens = path.split(",");
        if (tokens.length % 2 !== 0)
            return [path];

        let segments = [];
        let currentSegment = [];
        for (let i = 0; i < tokens.length; i += 2) {
            let index = tokens[i];
            let nodeName = tokens[i + 1];
            if (index === "0" && nodeName === "#document") {
                segments.push(currentSegment.join(","));
                currentSegment = [];
            } else
                currentSegment.push(index, nodeName);
        }
        segments.push(currentSegment.join(","));
        return segments;
    }

    _findNodeByPathSegmentInFrontendTree(root, segment)
    {
        if (!root || root.destroyed || !segment)
            return null;

        let tokens = segment.split(",");
        if (tokens.length % 2 !== 0)
            return null;

        let node = root;
        for (let i = 0; i < tokens.length; i += 2) {
            if (!/^\d+$/.test(tokens[i]))
                return null;
            let childIndex = parseInt(tokens[i], 10);
            let childName = tokens[i + 1];

            let child = node.children?.[childIndex];
            if (!child || child.destroyed || child.nodeName() !== childName)
                return null;
            node = child;
        }
        return node;
    }

    async _pushNodeByPathToFrontend(path)
    {
        let segments = DOMManager._splitNodePathByFrameBoundaries(path);
        if (!segments.length || !segments[0])
            return null;

        let pageDocument = await this.requestDocument();
        if (!pageDocument)
            return null;

        let pushPathInTarget = async (target, targetPath) => {
            if (!target || target.isDestroyed || !target.hasCommand("DOM.pushNodeByPathToFrontend"))
                return null;

            let result = await this._invokeOnTarget(target, target.DOMAgent.pushNodeByPathToFrontend.invoke({path: targetPath}));
            if (!result || !result.nodeId || target.isDestroyed)
                return null;

            return this.nodeForIdInTarget(result.nodeId, target);
        };

        // Resolve the path hop by hop across spliced frame-target documents, since each agent only
        // knows paths rooted at its own document.
        let currentTarget = WI.assumingMainTarget();
        let segmentRoot = pageDocument;
        let accumulatedPath = segments[0];
        for (let i = 0; i < segments.length; ++i) {
            let isLastSegment = i === segments.length - 1;
            let node = !isLastSegment ? this._findNodeByPathSegmentInFrontendTree(segmentRoot, segments[i]) : null;
            if (!node)
                node = await pushPathInTarget(currentTarget, accumulatedPath);
            if (!node || node.destroyed)
                return null;

            if (isLastSegment)
                return node.id;

            let contentDocument = node.contentDocument;
            if (!contentDocument || contentDocument.destroyed)
                return null;

            let nextSegment = segments[i + 1];
            if (!nextSegment)
                return i + 1 === segments.length - 1 ? contentDocument.id : null;

            segmentRoot = contentDocument;
            if (this._isSplicedFrameDocument(contentDocument)) {
                currentTarget = contentDocument.owningTarget;
                accumulatedPath = nextSegment;
            } else
                accumulatedPath = `${accumulatedPath},0,#document,${nextSegment}`;
        }

        return null;
    }

    async performSearch(query, {caseSensitive, root, owner = null} = {})
    {
        // Resolves to null if the same owner starts a newer search first. Searches of different owners are independent.
        this.discardSearchResults(owner);

        let search = {sessions: []};
        this._activeSearches.set(owner, search);
        let isActive = () => this._activeSearches.get(owner) === search;

        let pageTarget = WI.assumingMainTarget();
        if (pageTarget && !pageTarget.hasDomain("DOM"))
            pageTarget = null;

        // The page target already searches the main frame. Provisional targets may never reply.
        let mainFrameIdentifier = WI.networkManager.mainFrame?.id;
        let frameTargets = WI.targets.filter((target) => {
            if (!(target instanceof WI.FrameTarget) || target.isProvisional || !target.hasDomain("DOM"))
                return false;
            return !pageTarget || !mainFrameIdentifier || target.executionContext?.frameId !== mainFrameIdentifier;
        });

        let targets = pageTarget ? [pageTarget, ...frameTargets] : frameTargets;
        if (!targets.length)
            return [];

        if (pageTarget)
            this.ensureDocument();

        // Commands to a destroyed target never settle.
        let targetRemovedPromises = new Map;
        for (let target of targets)
            targetRemovedPromises.set(target, Promise.withResolvers());

        let handleTargetRemoved = (event) => {
            targetRemovedPromises.get(event.data.target)?.resolve(null);
        };

        let send = (target, promise) => Promise.race([promise.catch(() => null), targetRemovedPromises.get(target).promise]);

        let startSearch = async (target) => {
            let commandArguments = {query, caseSensitive};
            if (target === pageTarget && root && !root.owningTarget)
                commandArguments.nodeIds = [root.id];

            let result = await send(target, target.DOMAgent.performSearch.invoke(commandArguments));
            if (!result)
                return null;

            // The backend keeps an entry even for zero results.
            if (!result.resultCount || !isActive()) {
                target.DOMAgent.discardSearchResults(result.searchId).catch(() => {});
                return null;
            }

            search.sessions.push({target, searchId: result.searchId});
            return result;
        };

        let fetchNodeIds = async (target, {searchId, resultCount}) => {
            let response = await send(target, target.DOMAgent.getSearchResults(searchId, 0, resultCount));
            return response?.nodeIds || [];
        };

        // A frame document is spliced into the page tree once its owner element is loaded. Load the owners
        // above it hop by hop, like for an inspected node: an owner that sits in another unspliced frame
        // document needs that document's owner next.
        let requestFrameOwners = async (frameDocument) => {
            let requestedDocuments = new Set;
            let topDocument = this._rootNodeOf(frameDocument);
            while (topDocument !== this._document) {
                if (!isActive() || requestedDocuments.has(topDocument) || !topDocument.frameIdentifier)
                    return;
                requestedDocuments.add(topDocument);

                // The owner's events arrive before the reply, so a splice below it has already happened.
                let frameId = topDocument.frameIdentifier;
                let owner = null;
                if (pageTarget?.hasCommand("DOM.requestFrameOwner")) {
                    let result = await send(pageTarget, pageTarget.DOMAgent.requestFrameOwner.invoke({frameId}));
                    if (result)
                        owner = this.nodeForId(result.nodeId);
                }
                if (!owner) {
                    let result = await this._requestFrameOwnerFromFrameTargets(frameId);
                    if (result)
                        owner = this.nodeForIdInFrameTarget(result.ownerNodeId, result.target);
                }
                if (!owner)
                    return;

                topDocument = this._rootNodeOf(owner);
            }
        };

        WI.targetManager.addEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved, this);

        try {
            let pageSearchPromise = pageTarget ? startSearch(pageTarget) : null;
            let frameSearchPromises = frameTargets.map(startSearch);

            let nodes = [];
            let pageSearch = await pageSearchPromise;
            if (pageSearch) {
                for (let nodeId of await fetchNodeIds(pageTarget, pageSearch)) {
                    let node = this.nodeForId(nodeId);
                    if (node)
                        nodes.push(node);
                }
            }

            if (!isActive())
                return null;

            // Same-process frames are also searched by the page target; don't report them twice.
            let framesWithPageTargetMatches = new Set;
            for (let node of nodes) {
                let frame = node.frame;
                if (frame)
                    framesWithPageTargetMatches.add(frame.id);
            }

            let frameTargetNodeLists = await Promise.all(frameTargets.map(async (target, index) => {
                let frameSearch = await frameSearchPromises[index];
                if (!frameSearch)
                    return [];

                let frameIdentifier = target.executionContext?.frameId;
                if (frameIdentifier && framesWithPageTargetMatches.has(frameIdentifier))
                    return [];

                let nodeIds = await fetchNodeIds(target, frameSearch);

                // Child frames in the same process have their own frame targets.
                let frameDocument = this.frameTargetDocumentForTarget(target);
                let frameNodes = [];
                for (let nodeId of nodeIds) {
                    let node = this.nodeForIdInFrameTarget(nodeId, target);
                    if (node && node.ownerDocument === frameDocument)
                        frameNodes.push(node);
                }

                if (root && frameNodes.length)
                    await requestFrameOwners(frameDocument);
                return frameNodes;
            }));

            if (!isActive())
                return null;

            let frameTargetNodes = frameTargetNodeLists.flat();
            if (!root)
                return nodes.concat(frameTargetNodes);

            return DOMManager._nodesUnderRootInTreeOrder(root, nodes.concat(frameTargetNodes));
        } finally {
            WI.targetManager.removeEventListener(WI.TargetManager.Event.TargetRemoved, handleTargetRemoved, this);
        }
    }

    discardSearchResults(owner = null)
    {
        let search = this._activeSearches.get(owner);
        if (!search)
            return;

        this._activeSearches.delete(owner);
        for (let {target, searchId} of search.sessions) {
            if (!target.isDestroyed)
                target.DOMAgent.discardSearchResults(searchId).catch(() => {});
        }
    }

    // A tree outline can only reveal nodes under its root, and frame documents that are not spliced into the page
    // tree are under no root. Results from every target are sorted in the order the outline shows them.
    static _nodesUnderRootInTreeOrder(root, nodes)
    {
        let paths = new Map;
        for (let node of nodes) {
            let path = [];
            let ancestor = node;
            for (; ancestor && ancestor !== root; ancestor = ancestor.parentNode)
                path.push(ancestor.index ?? -1);
            if (ancestor)
                paths.set(node, path.reverse());
        }

        return Array.from(paths.keys()).sort((a, b) => {
            let pathA = paths.get(a);
            let pathB = paths.get(b);
            for (let i = 0; i < pathA.length && i < pathB.length; ++i) {
                if (pathA[i] !== pathB[i])
                    return pathA[i] - pathB[i];
            }
            return pathA.length - pathB.length;
        });
    }

    // DOMObserver

    willDestroyDOMNode(nodeId)
    {
        let node = this._idToDOMNode[nodeId];
        node.markDestroyed();
        this._willDestroyFrameOwnerElement(node);
        delete this._idToDOMNode[nodeId];

        node.dispatchEventToListeners(WI.DOMNode.Event.Removed);
    }

    didAddEventListener(nodeId)
    {
        let node = this._idToDOMNode[nodeId];
        if (!node)
            return;

        node.dispatchEventToListeners(WI.DOMNode.Event.EventListenersChanged);
    }

    willRemoveEventListener(nodeId)
    {
        let node = this._idToDOMNode[nodeId];
        if (!node)
            return;

        node.dispatchEventToListeners(WI.DOMNode.Event.EventListenersChanged);
    }

    didFireEvent(nodeId, eventName, timestamp, data, target)
    {
        let node = target instanceof WI.FrameTarget ? this.nodeForIdInFrameTarget(nodeId, target) : this._idToDOMNode[nodeId];
        if (!node)
            return;

        node.didFireEvent(eventName, timestamp, data);
    }

    powerEfficientPlaybackStateChanged(nodeId, timestamp, isPowerEfficient, target)
    {
        let node = target instanceof WI.FrameTarget ? this.nodeForIdInFrameTarget(nodeId, target) : this._idToDOMNode[nodeId];
        if (!node)
            return;

        node.powerEfficientPlaybackStateChanged(timestamp, isPowerEfficient);
    }

    // CSSObserver

    nodeLayoutFlagsChanged(nodeId, layoutFlags, target)
    {
        let domNode = this.nodeForIdInTarget(nodeId, target);
        console.assert(domNode instanceof WI.DOMNode, domNode, nodeId);
        if (!domNode)
            return;

        domNode.layoutFlags = layoutFlags;
    }

    // Private

    _dispatchWhenDocumentAvailable(func, callback)
    {
        var callbackWrapper = DOMManager.wrapClientCallback(callback);

        function onDocumentAvailable()
        {
            if (this._document)
                func(callbackWrapper);
            else {
                if (callbackWrapper)
                    callbackWrapper("No document");
            }
        }
        this.requestDocument(onDocumentAvailable.bind(this));
    }

    _requestDocumentWithPromise()
    {
        this._documentPromise ||= new Promise((resolve, reject) => {
            if (this._document) {
                resolve(this._document);
                return;
            }

            this._requestDocumentWithCallback((doc) => {
                resolve(doc);
            });
        });
        return this._documentPromise;
    }

    _requestDocumentWithCallback(callback)
    {
        if (this._document) {
            callback(this._document);
            return;
        }

        if (this._pendingDocumentRequestCallbacks)
            this._pendingDocumentRequestCallbacks.push(callback);
        else
            this._pendingDocumentRequestCallbacks = [callback];

        if (this._hasRequestedDocument)
            return;

        if (!WI.pageTarget)
            return;

        if (!WI.pageTarget.hasDomain("DOM"))
            return;

        this._hasRequestedDocument = true;

        WI.pageTarget.DOMAgent.getDocument((error, root) => {
            if (!error)
                this._setDocument(root);

            for (let callback of this._pendingDocumentRequestCallbacks)
                callback(this._document);

            this._pendingDocumentRequestCallbacks = null;
        });
    }

    _attributeModified(nodeId, name, value)
    {
        var node = this._idToDOMNode[nodeId];
        if (!node)
            return;

        node._setAttribute(name, value);
        node.dispatchEventToListeners(WI.DOMNode.Event.AttributeModified, {name});
    }

    _attributeRemoved(nodeId, name)
    {
        var node = this._idToDOMNode[nodeId];
        if (!node)
            return;

        node._removeAttribute(name);
        node.dispatchEventToListeners(WI.DOMNode.Event.AttributeRemoved, {name});
    }

    _inlineStyleInvalidated(nodeIds)
    {
        for (var nodeId of nodeIds)
            this._attributeLoadNodeIds[nodeId] = true;
        if (this._loadNodeAttributesTimeout)
            return;
        this._loadNodeAttributesTimeout = setTimeout(this._loadNodeAttributes.bind(this), 0);
    }

    _loadNodeAttributes()
    {
        function callback(nodeId, error, attributes)
        {
            if (error) {
                WI.reportInternalError(error);
                return;
            }
            var node = this._idToDOMNode[nodeId];
            if (node) {
                node._setAttributesPayload(attributes);
                node.dispatchEventToListeners(WI.DOMNode.Event.AttributeModified, {name: "style"});
            }
        }

        this._loadNodeAttributesTimeout = 0;

        let target = WI.assumingMainTarget();

        for (var nodeId in this._attributeLoadNodeIds) {
            if (!(nodeId in this._idToDOMNode))
                continue;
            var nodeIdAsNumber = parseInt(nodeId);
            target.DOMAgent.getAttributes(nodeIdAsNumber, callback.bind(this, nodeIdAsNumber));
        }
        this._attributeLoadNodeIds = {};
    }

    _characterDataModified(nodeId, newValue)
    {
        var node = this._idToDOMNode[nodeId];
        node._nodeValue = newValue;
        node.dispatchEventToListeners(WI.DOMNode.Event.CharacterDataModified);
    }

    nodeForId(nodeId)
    {
        return this._idToDOMNode[nodeId] || null;
    }

    _documentUpdated()
    {
        this._pendingFrameNodeInspection = null;
        this._pendingInspectedFrameNode = null;
        this._setDocument(null);
    }

    _setDocument(payload)
    {
        this._unspliceFrameDocumentsUnder((ownerElement) => !ownerElement.owningTarget);

        for (let [id, node] of Object.entries(this._idToDOMNode)) {
            if (id.includes(":"))
                continue;
            node.markDestroyed();
            this._unregisterFrameOwnerElement(node);
            delete this._idToDOMNode[id];
        }

        for (let [key, breakpoint] of this._breakpointsForEventListeners) {
            if (breakpoint.eventListener.owningTarget)
                continue;
            this._breakpointsForEventListeners.delete(key);
            WI.domDebuggerManager.dispatchEventToListeners(WI.DOMDebuggerManager.Event.EventBreakpointRemoved, {breakpoint});
        }

        let newDocument = null;
        if (payload && "nodeId" in payload)
            newDocument = new WI.DOMNode(this, null, false, payload);

        if (this._document === newDocument)
            return;

        this._document = newDocument;

        // Force the promise to be recreated so that it resolves to the new document.
        this._documentPromise = null;

        if (!this._document)
            this._hasRequestedDocument = false;

        this._trySpliceUnsplicedFrameDocuments();

        this.dispatchEventToListeners(WI.DOMManager.Event.DocumentUpdated, {document: this._document});
    }

    _setDetachedRoot(payload)
    {
        new WI.DOMNode(this, null, false, payload);
    }

    _setChildNodes(parentId, payloads)
    {
        if (!parentId && payloads.length) {
            this._setDetachedRoot(payloads[0]);
            return;
        }

        var parent = this._idToDOMNode[parentId];
        if (!parent)
            return;

        if (parent.children) {
            for (let node of parent.children)
                node.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent});
        }

        parent._setChildrenPayload(payloads);

        for (let node of parent.children)
            node.dispatchEventToListeners(WI.DOMNode.Event.Inserted);

        // New iframe elements may have been loaded — try to splice pending frame documents.
        this._trySpliceUnsplicedFrameDocuments();
    }

    _childNodeCountUpdated(nodeId, newValue)
    {
        var node = this._idToDOMNode[nodeId];
        if (!node)
            return;
        node.childNodeCount = newValue;
        node.dispatchEventToListeners(WI.DOMNode.Event.ChildNodeCountUpdated);
    }

    _childNodeInserted(parentId, prevId, payload)
    {
        var parent = this._idToDOMNode[parentId];
        if (!parent)
            return;
        var prev = this._idToDOMNode[prevId];
        var node = parent._insertChild(prev, payload);
        this._idToDOMNode[node.id] = node;
        node.dispatchEventToListeners(WI.DOMNode.Event.Inserted);

        // A new iframe element may have been inserted — try to splice pending frame documents.
        this._trySpliceUnsplicedFrameDocuments();
    }

    _childNodeRemoved(parentId, nodeId)
    {
        var parent = this._idToDOMNode[parentId];
        var node = this._idToDOMNode[nodeId];
        if (!parent || !node)
            return;
        parent._removeChild(node);
        this._unbind(node);
        node.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent});
    }

    _customElementStateChanged(elementId, newState)
    {
        const node = this._idToDOMNode[elementId];
        node._customElementState = newState;
        node.dispatchEventToListeners(WI.DOMNode.Event.CustomElementStateChanged);
    }

    _pseudoElementAdded(parentId, pseudoElement)
    {
        var parent = this._idToDOMNode[parentId];
        if (!parent)
            return;

        var node = new WI.DOMNode(this, parent.ownerDocument, false, pseudoElement);
        node.parentNode = parent;
        this._idToDOMNode[node.id] = node;
        console.assert(!parent.pseudoElements().get(node.pseudoType()));
        parent.pseudoElements().set(node.pseudoType(), node);
        node.dispatchEventToListeners(WI.DOMNode.Event.Inserted);
    }

    _pseudoElementRemoved(parentId, pseudoElementId)
    {
        var pseudoElement = this._idToDOMNode[pseudoElementId];
        if (!pseudoElement)
            return;

        var parent = pseudoElement.parentNode;
        console.assert(parent);
        console.assert(parent.id === parentId);
        if (!parent)
            return;

        parent._removeChild(pseudoElement);
        this._unbind(pseudoElement);
        pseudoElement.dispatchEventToListeners(WI.DOMNode.Event.Removed, {parent});
    }

    _unbind(node)
    {
        node.markDestroyed();

        this._unregisterFrameOwnerElement(node);
        delete this._idToDOMNode[node.id];

        for (let child of node.children ?? []) {
            if (this._isSplicedFrameDocument(child))
                this._unspliceFrameDocument(child);
            else
                this._unbind(child);
        }

        let templateContent = node.templateContent();
        if (templateContent)
            this._unbind(templateContent);

        for (let pseudoElement of node.pseudoElements().values())
            this._unbind(pseudoElement);

        // FIXME: Handle shadow roots.
    }

    get restoreSelectedNodeIsAllowed()
    {
        return this._restoreSelectedNodeIsAllowed;
    }

    inspectElement(nodeId, options = {})
    {
        var node = this._idToDOMNode[nodeId];
        if (!node || !node.ownerDocument)
            return;

        // This code path is hit by "Reveal in DOM Tree" and clicking element links/console widgets.
        // Unless overridden by callers, assume that this is navigation is initiated by a Inspect mode.
        let initiatorHint = options.initiatorHint || WI.TabBrowser.TabNavigationInitiator.Inspect;

        // A node of a frame target, such as the node of a Timeline record, may not be in the page tree.
        if (node.owningTarget && !this._isInPageTree(node))
            this._inspectFrameTargetNode(node, initiatorHint);
        else
            this._dispatchDOMNodeWasInspected(node, initiatorHint);

        this._didInspectNodeInTarget(WI.assumingMainTarget());
    }

    inspectElementInFrameTarget(target, nodeId)
    {
        // Same as inspectNodeObject(): don't let the Elements tab's restore of the last selected node
        // replace this selection once the page tree finishes loading.
        this._restoreSelectedNodeIsAllowed = false;

        let node = this.nodeForIdInFrameTarget(nodeId, target);
        console.assert(node, "Missing node for inspected frame target node id", nodeId);
        if (node)
            this._inspectFrameTargetNode(node);

        this._didInspectNodeInTarget(target);
    }

    async _inspectFrameTargetNode(node, initiatorHint)
    {
        // A later inspection replaces this one, even while this one is waiting.
        let inspection = {node, initiatorHint};
        this._pendingFrameNodeInspection = inspection;
        this._pendingInspectedFrameNode = null;

        // The main frame and the frames in its process also have frame targets, whose documents are already in the
        // page tree and never splice in. Reveal the page tree's copy of their nodes.
        if (!this._isInPageTree(node)) {
            let pageTreeNode = await this._pageTreeNodeForFrameTargetNode(node).catch((error) => {
                WI.reportInternalError(error);
                return null;
            });
            if (this._pendingFrameNodeInspection !== inspection)
                return;

            if (node.destroyed) {
                this._pendingFrameNodeInspection = null;
                return;
            }

            if (pageTreeNode && !pageTreeNode.destroyed) {
                this._dispatchDOMNodeWasInspected(pageTreeNode, initiatorHint);
                return;
            }
        }

        // The documents of other frames splice in once the owner elements above them arrive.
        this._pendingInspectedFrameNode = node;
        this._frameOwnerRequestedDocuments = new WeakSet;
        this._revealPendingInspectedFrameNode();
    }

    _dispatchDOMNodeWasInspected(node, initiatorHint)
    {
        // This replaces any inspection of a frame target node that is still pending.
        this._pendingFrameNodeInspection = null;
        this._pendingInspectedFrameNode = null;
        this.dispatchEventToListeners(WI.DOMManager.Event.DOMNodeWasInspected, {node, initiatorHint});
    }

    _didInspectNodeInTarget(inspectingTarget)
    {
        // Only the target that consumed the click left selection mode on its own.
        if (this._inspectModeEnabled) {
            for (let target of WI.targets) {
                if (target !== inspectingTarget && target.hasCommand("DOM.setInspectModeEnabled"))
                    this._setInspectModeEnabledForTarget(target, false);
            }
        }

        this._inspectModeEnabled = false;
        this.dispatchEventToListeners(WI.DOMManager.Event.InspectModeStateChanged);
    }

    _setInspectModeEnabledForTarget(target, enabled, configs = {})
    {
        return target.DOMAgent.setInspectModeEnabled.invoke({enabled, ...configs}).catch((error) => {
            // A frame target can go away (navigation, process exit) while this is in flight.
            if (WI.targets.includes(target))
                WI.reportInternalError(error);
        });
    }

    async inspectNodeObject(remoteObject)
    {
        this._restoreSelectedNodeIsAllowed = false;

        let nodeId = await new Promise((resolve) => {
            remoteObject.pushNodeToFrontend(resolve);
        });
        console.assert(nodeId || remoteObject.target.isDestroyed);
        if (!nodeId)
            return;

        let domNode = this.nodeForId(nodeId);
        if (!domNode)
            return;

        let isAttachedToInspectedTree = this.isNodeInPageTree(domNode)
            || (domNode.owningTarget instanceof WI.FrameTarget && this._rootNodeOf(domNode) === this.frameTargetDocumentForTarget(domNode.owningTarget));
        if (!isAttachedToInspectedTree)
            return;

        if (domNode.owningTarget instanceof WI.FrameTarget)
            this.inspectElementInFrameTarget(domNode.owningTarget, domNode.backendNodeId);
        else
            this.inspectElement(nodeId);

        // Re-resolve the node in the console's object group when adding to the console.
        WI.RemoteObject.resolveNode(domNode, WI.RuntimeManager.ConsoleObjectGroup).then((resolvedRemoteObject) => {
            WI.consoleLogViewController.appendImmediateExecutionWithResult(WI.UIString("Selected Element"), resolvedRemoteObject, {addSpecialUserLogClass: true});
        });
    }

    highlightDOMNodeList(nodes, mode)
    {
        this.cancelPendingHighlightHide();

        // A single highlightNodeList carries IDs for one target only, so group by owning target and
        // send one command each. Frame-target nodes need their raw backend ID, not the scoped one.
        let nodeIdsByTarget = new Map();
        for (let node of nodes) {
            console.assert(node instanceof WI.DOMNode, node);
            console.assert(!node.destroyed, node);
            if (node.destroyed)
                continue;

            let target = node.owningTarget || WI.assumingMainTarget();
            let nodeIds = nodeIdsByTarget.get(target);
            if (!nodeIds) {
                nodeIds = [];
                nodeIdsByTarget.set(target, nodeIds);
            }
            nodeIds.push(node.backendNodeId);
        }

        // Clear targets not receiving a list, so a stale highlight elsewhere does not draw alongside.
        this.hideDOMNodeHighlight({excludedTargets: new Set(nodeIdsByTarget.keys())});

        for (let [target, nodeIds] of nodeIdsByTarget) {
            target.DOMAgent.highlightNodeList.invoke({
                nodeIds,
                ...WI.DOMManager.buildHighlightConfigs(mode),
            });
        }
    }

    highlightSelector(selectorString, node, mode)
    {
        console.assert(node instanceof WI.DOMNode, node);
        let target = node.owningTarget || WI.assumingMainTarget();
        // A node of a same-process child frame whose document is not spliced in yet is owned by the parent's
        // frame target, which would match the selector against the parent's document, so highlight only the node.
        let inUnsplicedChildDocument = node.owningTarget && node.ownerDocument !== this.frameTargetDocumentForTarget(target);
        if (!target.hasCommand("DOM.highlightSelector") || inUnsplicedChildDocument) {
            node.highlight(mode);
            return;
        }

        this.cancelPendingHighlightHide();

        this.hideDOMNodeHighlight({excludedTargets: new Set([target])});

        target.DOMAgent.highlightSelector.invoke({
            selectorString,
            // node.frame can fall back to the parent frame, which a frame target would reject.
            frameId: node.owningTarget ? undefined : node.frame?.id,
            ...WI.DOMManager.buildHighlightConfigs(mode),
        });
    }

    highlightRect(rect, usePageCoordinates, target)
    {
        target ||= WI.assumingMainTarget();
        target.DOMAgent.highlightRect.invoke({
            x: rect.x,
            y: rect.y,
            width: rect.width,
            height: rect.height,
            color: {r: 111, g: 168, b: 220, a: 0.66},
            outlineColor: {r: 255, g: 229, b: 153, a: 0.66},
            usePageCoordinates
        });
    }

    cancelPendingHighlightHide()
    {
        if (!this._hideDOMNodeHighlightTimeout)
            return;

        clearTimeout(this._hideDOMNodeHighlightTimeout);
        this._hideDOMNodeHighlightTimeout = undefined;
    }

    hideDOMNodeHighlight({excludedTargets} = {})
    {
        for (let target of WI.targets) {
            if (excludedTargets && excludedTargets.has(target))
                continue;
            if (target.hasCommand("DOM.hideHighlight"))
                target.DOMAgent.hideHighlight();
        }
    }

    highlightDOMNodeForTwoSeconds(node)
    {
        console.assert(!node || node instanceof WI.DOMNode, node);
        if (!node || node.destroyed)
            return;

        node.highlight();

        // Bind an empty options object: setTimeout would otherwise pass the timer id as the first argument.
        this._hideDOMNodeHighlightTimeout = setTimeout(this.hideDOMNodeHighlight.bind(this, {}), 2000);
    }

    get inspectModeEnabled()
    {
        return this._inspectModeEnabled;
    }

    set inspectModeEnabled(enabled)
    {
        if (enabled === this._inspectModeEnabled)
            return;

        // Each target's DOM agent selects nodes only in the frames it owns, so enable every target.
        let targets = WI.targets.filter((target) => target.hasCommand("DOM.setInspectModeEnabled"));
        if (!targets.length)
            return;

        // Update the state now, so a second toggle before the commands resolve sees it.
        this._inspectModeEnabled = enabled;

        let configs = WI.DOMManager.buildHighlightConfigs();
        Promise.all(targets.map((target) => this._setInspectModeEnabledForTarget(target, enabled, configs))).then(() => {
            this.dispatchEventToListeners(WI.DOMManager.Event.InspectModeStateChanged);
        });
    }

    setInspectedNode(node)
    {
        console.assert(node instanceof WI.DOMNode);
        if (node === (this._pendingInspectedNode || this._inspectedNode))
            return;

        console.assert(!node.destroyed, node);
        if (node.destroyed)
            return;

        // Targets in different processes can reply out of order, so only the latest request may update the inspected
        // node and clear $0 in the other targets.
        this._pendingInspectedNode = node;

        let callback = (error) => {
            if (this._pendingInspectedNode !== node)
                return;

            this._pendingInspectedNode = null;

            console.assert(!error, error);
            if (error)
                return;

            let lastInspectedNode = this._inspectedNode;
            this._inspectedNode = node;

            this._clearInspectedNodeInOtherTargets(target);

            this.dispatchEventToListeners(WI.DOMManager.Event.InspectedNodeChanged, {lastInspectedNode});
        };

        let target = node.owningTarget || WI.assumingMainTarget();
        target.DOMAgent.setInspectedNode(node.backendNodeId, callback);
    }

    getSupportedEventNames(callback)
    {
        if (!this._getSupportedEventNamesPromise) {
            let target = WI.assumingMainTarget();
            this._getSupportedEventNamesPromise = target.DOMAgent.getSupportedEventNames()
            .then(({eventNames}) => new Set(eventNames));
        }

        return this._getSupportedEventNamesPromise;
    }

    setEventListenerDisabled(eventListener, disabled)
    {
        let target = eventListener.owningTarget || WI.assumingMainTarget();
        target.DOMAgent.setEventListenerDisabled(eventListener.eventListenerId, disabled);
    }

    setBreakpointForEventListener(eventListener)
    {
        if (!DOMManager.supportsBreakpointForEventListener(eventListener))
            return;

        let key = DOMManager._keyForEventListener(eventListener.eventListenerId, eventListener.owningTarget);
        let breakpoint = this._breakpointsForEventListeners.get(key);
        if (breakpoint) {
            console.assert(breakpoint.disabled);
            breakpoint.disabled = false;
            return;
        }

        breakpoint = new WI.EventBreakpoint(WI.EventBreakpoint.Type.Listener, {eventName: eventListener.type, eventListener});
        console.assert(!breakpoint.disabled);

        this._breakpointsForEventListeners.set(key, breakpoint);

        for (let target of this._targetsForEventListener(eventListener))
            this._setEventBreakpoint(breakpoint, target);

        WI.debuggerManager.addProbesForBreakpoint(breakpoint);

        WI.domDebuggerManager.dispatchEventToListeners(WI.DOMDebuggerManager.Event.EventBreakpointAdded, {breakpoint});
    }

    removeBreakpointForEventListener(eventListener)
    {
        let breakpoint = this._breakpointsForEventListeners.take(DOMManager._keyForEventListener(eventListener.eventListenerId, eventListener.owningTarget));
        if (!breakpoint)
            return;

        // Disable the breakpoint first, so removing actions doesn't re-add the breakpoint.
        breakpoint.disabled = true;
        breakpoint.clearActions();

        WI.debuggerManager.removeProbesForBreakpoint(breakpoint);

        WI.domDebuggerManager.dispatchEventToListeners(WI.DOMDebuggerManager.Event.EventBreakpointRemoved, {breakpoint});
    }

    removeEventListenerBreakpointsForNode(domNode)
    {
        for (let breakpoint of Array.from(this._breakpointsForEventListeners.values())) {
            let eventListener = breakpoint.eventListener;
            if (eventListener.nodeId && DOMManager.keyForNodeId(eventListener.nodeId, eventListener.owningTarget) === domNode.id)
                this.removeBreakpointForEventListener(eventListener);
        }
    }

    breakpointForEventListenerId(eventListenerId, target)
    {
        return this._breakpointsForEventListeners.get(DOMManager._keyForEventListener(eventListenerId, target)) || null;
    }

    // Private

    static _keyForEventListener(eventListenerId, target)
    {
        return DOMManager.keyForNodeId(eventListenerId, target);
    }

    _clearInspectedNodeInOtherTargets(owningTarget)
    {
        // Under Site Isolation, only the targets in one process share $0. In the others, $0 should be null, as for
        // a node of another origin without Site Isolation. The backend ignores the clear in targets that share $0
        // with the owning target.
        for (let target of WI.targets) {
            if (target !== owningTarget && target.hasCommand("DOM.clearInspectedNode"))
                target.DOMAgent.clearInspectedNode();
        }
    }

    _targetsForEventListener(eventListener)
    {
        if (eventListener.owningTarget)
            return this._frameTargetDOMData.has(eventListener.owningTarget) ? [eventListener.owningTarget] : [];
        return WI.targets.filter((target) => !(target instanceof WI.FrameTarget) && target.hasDomain("DOM"));
    }

    _setEventBreakpoint(breakpoint, target)
    {
        console.assert(!breakpoint.disabled, breakpoint);

        let eventListener = breakpoint.eventListener;
        console.assert(eventListener);

        target.DOMAgent.setBreakpointForEventListener.invoke({
            eventListenerId: eventListener.eventListenerId,
            options: breakpoint.optionsToProtocol(),
        });
    }

    _removeEventBreakpoint(breakpoint, target)
    {
        let eventListener = breakpoint.eventListener;
        console.assert(eventListener);

        target.DOMAgent.removeBreakpointForEventListener(eventListener.eventListenerId);
    }

    _handleEventBreakpointDisabledStateChanged(event)
    {
        let breakpoint = event.target;

        // Non-specific event listener breakpoints are handled by `DOMDebuggerManager`.
        if (!breakpoint.eventListener)
            return;

        for (let target of this._targetsForEventListener(breakpoint.eventListener)) {
            if (breakpoint.disabled)
                this._removeEventBreakpoint(breakpoint, target);
            else
                this._setEventBreakpoint(breakpoint, target);
        }
    }

    _handleEventBreakpointEditablePropertyChanged(event)
    {
        let breakpoint = event.target;

        // Non-specific event listener breakpoints are handled by `DOMDebuggerManager`.
        if (!breakpoint.eventListener)
            return;

        if (breakpoint.disabled)
            return;

        for (let target of this._targetsForEventListener(breakpoint.eventListener)) {
            // Clear the old breakpoint from the backend before setting the new one.
            this._removeEventBreakpoint(breakpoint, target);
            this._setEventBreakpoint(breakpoint, target);
        }
    }

    _handleEventBreakpointActionsChanged(event)
    {
        let breakpoint = event.target;

        // Non-specific event listener breakpoints are handled by `DOMDebuggerManager`.
        if (!breakpoint.eventListener)
            return;

        this._handleEventBreakpointEditablePropertyChanged(event);

        WI.debuggerManager.updateProbesForBreakpoint(breakpoint);
    }

    _mainResourceDidChange(event)
    {
        if (!event.target.isMainFrame())
            return;

        this._restoreSelectedNodeIsAllowed = true;

        this.ensureDocument();

        WI.DOMNode.resetDefaultLayoutOverlayConfiguration();
    }
};

WI.DOMManager.Event = {
    DocumentUpdated: "dom-manager-document-updated",
    DOMNodeWasInspected: "dom-manager-dom-node-was-inspected",
    FrameDocumentAvailable: "dom-manager-frame-document-available",
    InspectedNodeChanged: "dom-manager-inspected-node-changed",
    InspectModeStateChanged: "dom-manager-inspect-mode-state-changed",
};
