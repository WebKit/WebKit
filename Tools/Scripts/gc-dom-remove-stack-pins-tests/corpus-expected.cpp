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

// Test corpus for gc-dom-remove-stack-pins. Each `// EXPECT: <rule>` marks a site the tool must rewrite with
// that rule; `// EXPECT-SKIP: <reason>` marks a site it must leave alone, for that reason. Lines without a
// marker must have no rewrite. `// EXPECT: R7 else <reason>`: a keep-alive, and without R7 a skip for <reason>.
// corpus-expected.cpp is the rewritten file; it must compile (against the real bindings/js/GCKeepAlive.h).

#include <WebCore/GCKeepAlive.h>
#include <coroutine>
#include <wtf/CheckedPtr.h>
#include <wtf/CheckedRef.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>
#include <wtf/StdLibExtras.h>
#include <wtf/Vector.h>

namespace WebCore {

struct ElementData {
    int count { 0 };
};

class EventTarget : public CanMakeCheckedPtr<EventTarget> {
public:
    using WTFIsFastMallocAllocated = int;
    void ref() const;
    void deref() const;
    unsigned refCount() const;
};

class ContainerNode;

class Node : public EventTarget {
public:
    using GCRootType = Node;
    static const GCTypeInfo s_gcTypeInfo;
    ContainerNode* parentNode() const;
    Node* firstChild() const;
    bool isConnected() const;
    void remove();
    bool hasOneRef() const { return refCount() == 1; }
};

class ContainerNode : public Node {
};

class Element : public ContainerNode {
public:
    void focus();
    const ElementData& elementData() const;
    void dispatchSomething();
    void dispatchThenDetach();
    void inlineProtect()
    {
        dispatchSomething();
    }
};

class Other : public RefCounted<Other> {
public:
    void doIt();
};

bool isMainThread();
void useElement(Element&);
void useNode(Node*);
void useData(const ElementData&);
void takeRef(Ref<Element>&&);
void takeRefCopy(Ref<Element>);
void takeConstRef(const Ref<Element>&);
void callLater(void (*)());
template<typename Function> void callNow(const Function& function) { function(); }
Ref<Element> makeElement();
RefPtr<Node> maybeNode();
template<typename Target> Target* dynamicDowncast(Node* node [[clang::lifetimebound]]);

#define FOCUS(element) element->focus()
#define USE_TWICE(node) do { useNode(node); useNode(node); } while (0)
#define ASSERT_CONNECTED(node) ((void)0)

struct ElementRange {
    struct Iterator {
        Element** position;
        Element& operator*() const { return **position; }
        Iterator& operator++() { ++position; return *this; }
        bool operator==(const Iterator&) const = default;
    };
    Iterator begin() const;
    Iterator end() const;
};

struct Task {
    struct promise_type {
        Task get_return_object() { return { }; }
        std::suspend_never initial_suspend() { return { }; }
        std::suspend_never final_suspend() noexcept { return { }; }
        void return_void() { }
        void unhandled_exception() { }
    };
};

void basicCTAD(Element& element)
{
    auto& protectedElement = element; // EXPECT: R1
    protectedElement.focus();
    useElement(protectedElement);
    useElement(protectedElement);
    useNode(&protectedElement);
    protectedElement.focus();
}

void explicitTypes(Element& element)
{
    Node& node = element; // EXPECT: R1
    node.remove();
    Element& braced = element; // EXPECT: R1
    braced.focus();
}

void pointers(Element& element)
{
    {
        auto* parent = element.parentNode(); // EXPECT: R1
        if (parent)
            parent->remove();
        if (!parent || element.parentNode() == parent)
            return;
    }
    for (auto* node = element.parentNode(); node; node = node->parentNode()) // EXPECT: R1
        node->remove();
    {
        Node* current = &element; // EXPECT: R1
        while (current) {
            current->remove();
            current = current->firstChild();
        }
    }
    {
        Node* uninitialized = nullptr; // EXPECT: R1
        uninitialized = element.firstChild();
        useNode(uninitialized);
    }
    bool flag = element.isConnected();
    auto* chosen = flag ? element.parentNode() : nullptr; // EXPECT: R1
    useNode(chosen);
}

void conditionVariables(Element& element)
{
    if (RefPtr parent = element.parentNode()) // EXPECT-SKIP: condition-only
        element.focus();
    else if (RefPtr child = element.firstChild()) // EXPECT-SKIP: condition-only
        element.focus();
    if (auto* used = element.parentNode()) // EXPECT: R1
        used->remove();
    if (auto* initStatement = element.parentNode(); initStatement) // EXPECT: R1
        return;
    if (GCKeepAlivePtr usedByBody = element.parentNode(); usedByBody) // EXPECT: R7 else live-past-last-use
        element.focus();
    while (RefPtr loopCondition = element.firstChild()) // EXPECT-SKIP: condition-only
        element.focus();
}

struct NodeHolder {
    Ref<Node> node;
};
NodeHolder makeHolder();

void sharedDeclarations(Element& element)
{
    for (RefPtr<Node> ancestor = element.parentNode(), parent; ancestor; ancestor = parent.get()) // EXPECT-SKIP: multiple-declarators
        parent = ancestor->parentNode();
    RefPtr<Node> fromTemporary = element.parentNode(); // EXPECT-SKIP: init:dangling-temporary
    if (!fromTemporary)
        fromTemporary = makeHolder().node.ptr();
    useNode(fromTemporary.get());
    if (RefPtr castFromTemporary = dynamicDowncast<Element>(maybeNode().get())) // EXPECT-SKIP: init:dangling-temporary
        castFromTemporary->focus();
}

void assignedOnly(Element& element, bool flag)
{
    RefPtr<Node> protector; // EXPECT-SKIP: assigned-only
    if (flag)
        protector = element.parentNode();
    RefPtr<Node> reassigned = element.parentNode(); // EXPECT-SKIP: assigned-only
    reassigned = element.firstChild();
    element.focus();
}

void detach(Element&);
Element* currentElement();
Node* weaklyHeld();

// A protector that keeps its object alive past its last use, over code that may reach it another way
// (DocumentWriter::begin's existingDocument).
void keepsAlivePastLastUse(Element& element)
{
    GCKeepAlivePtr existing = currentElement(); // EXPECT: R7 else live-past-last-use
    if (existing)
        existing->focus();
    detach(element);
    useNode(weaklyHeld());
}

void lastUseIsLastCall(Element& element)
{
    auto* existing = currentElement(); // EXPECT: R1
    detach(element);
    if (existing)
        existing->focus();
}

void liveAcrossLoop(Element& element)
{
    Node* node = element.parentNode(); // EXPECT: R1
    for (int i = 0; i < 3; ++i) {
        detach(element);
        useNode(node);
        detach(element);
    }
}

void protectInFullExpression(Element& element, bool flag)
{
    if (element.isConnected() && flag) // EXPECT: R2
        return;
    if (keepAlive(element)->isConnected() && element.parentNode()) // EXPECT: R7 else live-past-last-use
        return;
    useNode((keepAlive(element)->focus(), weaklyHeld())); // EXPECT: R7 else live-past-last-use
}

void ternaryOperands(Element& element, bool flag)
{
    RefPtr<Node> first = element.parentNode(); // EXPECT-SKIP: unsupported-use:ternary
    RefPtr<Node> second = element.firstChild(); // EXPECT-SKIP: unsupported-use:ternary
    auto* chosen = (flag ? first : second).get(); // EXPECT: R1
    useNode(chosen);
}

struct Holder {
    RefPtr<Element> m_element;
    Ref<Element> m_ref;
    Other& m_other;

    void members()
    {
        {
            auto* element = m_element.get(); // EXPECT: R1
            element->focus();
        }
        {
            auto& reference = m_ref.get(); // EXPECT: R1
            reference.focus();
        }
        {
            Node* assigned = nullptr; // EXPECT: R1
            assigned = m_element.get();
            useNode(assigned);
        }
        m_element->focus(); // EXPECT: R2
        Ref other = protect(m_other);
        other->doIt();
        protect(m_other)->doIt();
    }
};

void protectCalls(Element& element, Element* pointer)
{
    auto& protectedElement = element; // EXPECT: R1
    protectedElement.focus();
    {
        auto* parent = element.parentNode(); // EXPECT: R1
        parent->remove();
    }
    element.focus(); // EXPECT: R2
    element.parentNode()->remove(); // EXPECT: R2
    pointer->focus(); // EXPECT: R2
    useElement(element); // EXPECT: R2
    takeRef(protect(element)); // EXPECT-SKIP: protect-into-sink
}

void Element::dispatchSomething()
{
    focus();
}

void unusedProtectors(Element& element)
{
    {
        element.focus();
    }
    Ref created = makeElement(); // EXPECT-SKIP: init:owning-temporary
    RefPtr dangling = maybeNode().get(); // EXPECT-SKIP: init:dangling-temporary
    useNode(dangling.get());
}

Ref<Element> escapes(Element& element)
{
    Ref returned = element; // EXPECT-SKIP: returned
    returned->focus();
    return returned;
}

void captures(Element& element)
{
    Ref byValue = element; // EXPECT-SKIP: captured
    byValue->focus();
    callNow([byValue] { byValue->focus(); });
    Ref byReference = element; // EXPECT-SKIP: captured
    byReference->focus();
    callNow([&] { byReference->focus(); });
    callNow([&] {
        Ref inside = element; // EXPECT-SKIP: in-closure
        inside->focus();
    });
}

void moves(Element& element)
{
    Ref moved = element; // EXPECT-SKIP: move
    moved->focus();
    takeRef(WTF::move(moved));
    Ref copied = element; // EXPECT-SKIP: copied-into-param
    takeRefCopy(copied);
    Ref constReference = element; // EXPECT-SKIP: passed-as-smart-pointer
    takeConstRef(constReference);
    RefPtr<Element> released = &element; // EXPECT-SKIP: move
    takeRef(released.releaseNonNull());
}

void addresses(Element& element)
{
    Ref taken = element; // EXPECT-SKIP: address-taken
    auto* address = &taken;
    (*address)->focus();
    Ref rebound = element; // EXPECT-SKIP: unsupported-use:rebind
    rebound = element;
    Ref copy = element; // EXPECT-SKIP: unsupported-use:copyRef
    takeRef(copy.copyRef());
}

void localCopies(Element& element)
{
    {
        auto& first = element; // EXPECT: R1
        auto& second = first; // EXPECT: R1
        second.focus();
        first.focus();
    }
    RefPtr deducedSource = element.parentNode(); // EXPECT-SKIP: unsupported-use:auto-copy
    auto deduced = deducedSource;
    useNode(deduced.get());
    GCKeepAlivePtr<Node> third = element.parentNode(); // EXPECT: R7 else live-past-last-use
    Node* fourth = nullptr; // EXPECT: R1
    fourth = third.get();
    useNode(fourth);
}

void macros(Element& element)
{
    {
        Node* twice = element.parentNode(); // EXPECT: R1
        USE_TWICE(twice);
    }
    Ref inMacro = element; // EXPECT-SKIP: text-mismatch
    FOCUS(inMacro);
    Ref inAssert = element; // EXPECT-SKIP: unseen-use
    inAssert->focus();
    ASSERT_CONNECTED(inAssert->isConnected());
    Ref inIf = element; // EXPECT-SKIP: unseen-use
    inIf->focus();
#if 0
    inIf->remove();
#endif
}

template<typename T> void templated(T& node)
{
    Ref protectedNode = node;
    protectedNode->remove();
    protect(node)->remove();
}

void instantiate(Element& element)
{
    templated(element);
}

static void observes(Node& node)
{
    if (node.refCount() > 1)
        node.remove();
    Ref protectedNode = node; // EXPECT-SKIP: refcount-observer
    protectedNode->remove();
}

void callsObserver(Element& element)
{
    Ref protectedElement = element; // EXPECT-SKIP: calls-refcount-observer
    protectedElement->focus();
    observes(protectedElement);
}

void callsOtherClassHasOneRef(Element& element, Other& other)
{
    auto& protectedElement = element; // EXPECT: R1
    if (other.hasOneRef())
        return;
    protectedElement.focus();
}

void callsNodeHasOneRef(Element& element)
{
    Ref protectedElement = element; // EXPECT-SKIP: refcount-observer
    if (protectedElement->hasOneRef())
        protectedElement->focus();
}

void ownedMemory(Element& element)
{
    GCKeepAliveRef owner = element; // EXPECT: R7 else owned-memory
    auto& data = owner->elementData();
    owner->focus();
    useData(data);
    auto& stillUsed = element; // EXPECT: R1
    auto& otherData = stillUsed.elementData();
    useData(otherData);
    stillUsed.focus();
}

void offMainThread(Element& element)
{
    if (!isMainThread())
        return;
    Ref protectedElement = element; // EXPECT-SKIP: thread
    protectedElement->focus();
}

Task coroutine(Element& element)
{
    Ref protectedElement = element; // EXPECT-SKIP: coroutine
    protectedElement->focus();
    co_return;
}

void checked(Element& element)
{
    auto* checkedPointer = &element; // EXPECT: R4
    checkedPointer->focus();
    auto& checkedReference = element; // EXPECT: R4
    checkedReference.focus();
    useElement(checkedReference);
}

void loops(const Vector<Ref<Element>>& elements, const ElementRange& range, const Vector<RefPtr<Node>>& nodes)
{
    for (Element& element : elements) // EXPECT: R6
        element.focus();
    for (auto& element : range) // EXPECT: R6
        element.focus();
    for (RefPtr node : nodes) // EXPECT-SKIP: init:loop-smart-lvalue
        node->remove();
    for (Node& node : elements) // EXPECT: R6
        node.remove();
}

static void helper(Element& element) // EXPECT: R5
{
    element.focus();
}

static void helperByValue(Element& element) // EXPECT: R5
{
    element.focus();
}

static void helperByValueThenCall(Ref<Element> element) // EXPECT-SKIP: live-past-last-use
{
    element->focus();
    useNode(weaklyHeld());
}

static void helperMoves(Ref<Element> element) // EXPECT-SKIP: move
{
    takeRef(WTF::move(element));
}

static void helperAddressTaken(const Ref<Element>& element) // EXPECT-SKIP: param:function-address-taken
{
    element->focus();
}

void exported(const Ref<Element>& element) // EXPECT-SKIP: param:external-linkage
{
    element->focus();
}

void callHelpers(Element& element, Ref<Element>&& owned)
{
    helper(element);
    helperByValue(WTF::move(owned));
    helperByValueThenCall(element);
    helperMoves(element);
    helperAddressTaken(element);
    auto* function = &helperAddressTaken;
    (void)function;
}

void nonNodeTypes(Other& other)
{
    Ref protectedOther = other;
    protectedOther->doIt();
    protect(other)->doIt();
    RefPtr<Other> pointer = &other;
    pointer->doIt();
}

// R7: keep-alives. The DocumentWriter::begin pattern: the protector is last used before code that reaches the old
// document another way (FrameLoader::didBeginDocument() reads the previous window's document).
class Document : public ContainerNode {
public:
    bool hasPolicy() const;
    void takePolicy(Document&);
};

struct Frame {
    Document* document() const;
    void detachCurrentDocument();
    void setDocument(Document&);
    void didBeginDocument();
};

void beginDocument(Frame& frame, Document& document)
{
    // Keep the existing document alive through detachCurrentDocument(), as didBeginDocument() still uses it.
    GCKeepAlivePtr existingDocument = frame.document(); // EXPECT: R7 else live-past-last-use
    if (existingDocument && existingDocument->hasPolicy())
        document.takePolicy(*existingDocument);
    frame.detachCurrentDocument();
    frame.setDocument(document);
    frame.didBeginDocument();
}

void keepAliveForms(Element& element, Element* pointer, const Vector<Ref<Element>>& elements)
{
    {
        GCKeepAliveRef<Node> explicitType = *currentElement(); // EXPECT: R7 else live-past-last-use
        explicitType->remove();
        useNode(weaklyHeld());
    }
    {
        GCKeepAliveRef braced { *currentElement() }; // EXPECT: R7 else live-past-last-use
        useElement(braced);
        useNode(weaklyHeld());
    }
    {
        GCKeepAliveRef protector = *currentElement(); // EXPECT: R7 else live-past-last-use
        protector->focus();
        useNode(weaklyHeld());
    }
    {
        GCKeepAlivePtr checked = currentElement(); // EXPECT: R7 else live-past-last-use
        if (checked)
            checked->focus();
        useNode(weaklyHeld());
    }
    {
        // Reassigned: like a RefPtr, the old element stays alive up to the assignment.
        GCKeepAlivePtr reassigned = currentElement(); // EXPECT: R7 else live-past-last-use
        reassigned->focus();
        useNode(weaklyHeld());
        reassigned = currentElement();
        if (reassigned == pointer || !reassigned)
            return;
        reassigned->focus();
        useNode(weaklyHeld());
    }
    for (GCKeepAliveRef item : elements) { // EXPECT: R7 else live-past-last-use
        item->focus();
        useNode(weaklyHeld());
    }
    useNode((useElement(keepAlive(element)), weaklyHeld())); // EXPECT: R7 else live-past-last-use
    pointer->focus(); // EXPECT: R2
    useNode((keepAlive(pointer)->focus(), weaklyHeld())); // EXPECT: R7 else live-past-last-use
}

void Element::dispatchThenDetach()
{
    GCKeepAliveRef protectedThis { *this }; // EXPECT: R7 else live-past-last-use
    dispatchSomething();
    detach(*currentElement());
}

void keepAliveUses(Element& element)
{
    {
        GCKeepAliveRef sunk = *currentElement(); // EXPECT: R7 else live-past-last-use
        sunk->focus();
        takeRef(protect(sunk)); // EXPECT-SKIP: protect-into-sink
        useNode(weaklyHeld());
    }
    {
        // Copied into a local that stays a Ref (it is moved): the copy cannot be initialized from a keep-alive.
        Ref first = *currentElement(); // EXPECT-SKIP: r7:copied-to-local else live-past-last-use
        first->focus();
        Ref second = first; // EXPECT-SKIP: move
        takeRef(WTF::move(second));
        useNode(weaklyHeld());
    }
    {
        // Copied into a local that becomes a keep-alive too: the copy reads the first one with .get().
        GCKeepAliveRef first = *currentElement(); // EXPECT: R7 else live-past-last-use
        GCKeepAliveRef second = first.get(); // EXPECT: R7 else live-past-last-use
        second->focus();
        first->focus();
        useNode(weaklyHeld());
    }
}

static void keepAliveHazards(Element& element)
{
    Ref captured = element; // EXPECT-SKIP: captured
    captured->focus();
    callNow([&] { captured->focus(); });
    detach(element);
    Ref returned = element; // EXPECT-SKIP: move
    returned->focus();
    detach(element);
    takeRef(WTF::move(returned));
}

void callKeepAliveHazards(Element& element)
{
    keepAliveHazards(element);
}

// H2: a node's create() returns T&, and nothing pins the new node until a Ref is built from it.
class HTMLDivElement : public Element {
public:
    static HTMLDivElement& create();
};

class FreshNodeFactory {
public:
    Element& createElement();
    Element& elementForTesting();
};

void freshNodes(FreshNodeFactory& document)
{
    {
        GCKeepAliveRef div = HTMLDivElement::create(); // EXPECT: R8
        useElement(div);
    }
    {
        GCKeepAliveRef<Element> typed = HTMLDivElement::create(); // EXPECT: R8
        typed->focus();
    }
    {
        // A RefPtr from a T& (rare): left alone.
        RefPtr pointer = document.createElement(); // EXPECT-SKIP: init:reference-to-pointer
        pointer->focus();
    }
    {
        // Must outlive its last use: a keep-alive either way.
        GCKeepAliveRef outlives = HTMLDivElement::create(); // EXPECT: R8
        outlives->focus();
        useNode(weaklyHeld());
    }
    {
        // Not a create*() call: R1 as before.
        auto& other = document.elementForTesting(); // EXPECT: R1
        other.focus();
    }
    {
        // Moved into a sink: stays a Ref, which pins here.
        Ref sunk = HTMLDivElement::create(); // EXPECT-SKIP: move
        sunk->focus();
        takeRef(WTF::move(sunk));
    }
}

} // namespace WebCore
