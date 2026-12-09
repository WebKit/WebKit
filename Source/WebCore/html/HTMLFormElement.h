/*
 * Copyright (C) 1999 Lars Knoll (knoll@kde.org)
 *           (C) 1999 Antti Koivisto (koivisto@kde.org)
 *           (C) 2000 Dirk Mueller (mueller@kde.org)
 * Copyright (C) 2004-2019 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <WebCore/FormState.h>
#include <WebCore/FormSubmission.h>
#include <WebCore/GCRootedContainers.h>
#include <WebCore/GCWeak.h>
#include <WebCore/HTMLElement.h>
#include <WebCore/RadioButtonGroups.h>
#include <memory>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakHashSet.h>

namespace WebCore {

class DOMFormData;
class Event;
class FormListedElement;
class HTMLFormControlElement;
class HTMLFormControlsCollection;
class HTMLImageElement;
class ValidatedFormListedElement;

class HTMLFormElement final : public HTMLElement {
    WEBCORE_MAKE_NODE_ALLOCATED(HTMLFormElement);
public:
    template<typename Visitor> void visitGCMembers(Visitor&) const;
    static HTMLFormElement& create(Document&);
    static HTMLFormElement& create(const QualifiedName&, Document&);
    virtual ~HTMLFormElement();

    HTMLFormControlsCollection& elements();
    WEBCORE_EXPORT HTMLCollection& elementsForNativeBindings();
    GCRootedVector<Element*> namedElements(const AtomString&);
    bool isSupportedPropertyName(const AtomString&);

    bool isSupportedPropertyIndex(unsigned index) { return index < length(); }
    WEBCORE_EXPORT unsigned length();
    HTMLElement* item(unsigned index);
    std::optional<Variant<GCPersistent<RadioNodeList>, GCPersistent<Element>>> namedItem(const AtomString&);
    NODELETE Vector<AtomString> supportedPropertyNames() const;

    String enctype() const { return m_attributes.encodingType(); }

    bool shouldAutocomplete() const;

    WEBCORE_EXPORT const AtomString& autocomplete() const;

    void registerFormListedElement(FormListedElement&);
    void unregisterFormListedElement(FormListedElement&);

    void addInvalidFormControl(const HTMLElement&);
    void removeInvalidFormControlIfNeeded(const HTMLElement&);

    void registerImgElement(HTMLImageElement&);
    void unregisterImgElement(HTMLImageElement&);

    void submitIfPossible(Event*, HTMLFormControlElement* = nullptr, FormSubmissionTrigger = NotSubmittedByJavaScript);
    WEBCORE_EXPORT void submit();
    void submitFromJavaScript();
    ExceptionOr<void> requestSubmit(HTMLElement* submitter);
    WEBCORE_EXPORT void reset();

    void submitImplicitly(Event&, bool fromImplicitSubmissionTrigger);

    NODELETE String name() const;

    NODELETE bool noValidate() const;

    String acceptCharset() const { return m_attributes.acceptCharset(); }
    void setAcceptCharset(const String&);

    WEBCORE_EXPORT String action() const;
    WEBCORE_EXPORT String method() const;
    bool isMethodPost() const { return method() == "post"_s; }

    DOMTokenList& relList();

    AtomString target() const final;
    AtomString effectiveTarget(const Event*, HTMLFormControlElement* submitter) const;

    NODELETE bool wasUserSubmitted() const;

    HTMLFormControlElement* findSubmitter(const Event*) const;

    HTMLFormControlElement* defaultButton() const;
    void resetDefaultButton();

    WEBCORE_EXPORT bool checkValidity();
    bool reportValidity();

    RadioButtonGroups& radioButtonGroups() LIFETIME_BOUND { return m_radioButtonGroups; }

    NODELETE WEBCORE_EXPORT const Vector<GCWeak<HTMLElement, WeakPtrImplWithEventTargetData>>& unsafeListedElements() const LIFETIME_BOUND;
    WEBCORE_EXPORT Vector<GCPersistent<FormListedElement>> copyListedElementsVector() const;
    Vector<GCPersistent<ValidatedFormListedElement>> copyValidatedListedElementsVector() const;
    const Vector<GCWeak<HTMLImageElement, WeakPtrImplWithEventTargetData>>& imageElements() const LIFETIME_BOUND { return m_imageElements; }

    StringPairVector textFieldValues() const;

    static HTMLFormElement* findClosestFormAncestor(const Element&);
    
    RefPtr<DOMFormData> constructEntryList(HTMLFormControlElement*, Ref<DOMFormData>&&, StringPairVector*);
    const FormSubmission::Attributes& attributes() const LIFETIME_BOUND { return m_attributes; }
    
private:
    HTMLFormElement(const QualifiedName&, Document&);

    NeedsPostConnectionSteps insertionSteps(InsertionType, ContainerNode&) final;
    void removingSteps(RemovalType, ContainerNode&) final;
    void movingSteps(MovingType, ContainerNode&, Node& subtreeRoot) final;
    void finishParsingChildren() final;

    void attributeChanged(const QualifiedName&, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason) final;
    NODELETE bool isURLAttribute(const Attribute&) const final;

    void resumeFromDocumentSuspension() final;

    void didMoveToNewDocument(Document& oldDocument, Document& newDocument) final;

    void submit(Event*, bool processingUserGesture, FormSubmissionTrigger, HTMLFormControlElement* submitter = nullptr);

    void submitDialog(Ref<FormSubmission>&&);

    unsigned formElementIndexWithFormAttribute(Element*, unsigned rangeStart, unsigned rangeEnd);
    unsigned formElementIndex(FormListedElement&);

    bool validateInteractively();
    void notifyAccessibilityOfSubmissionWithoutNavigation(HTMLFormControlElement* submitter);
    void notifyAccessibilityThatSubmissionWillNavigate();

    // Validates each of the controls, and stores controls of which 'invalid'
    // event was not canceled to the specified vector. Returns true if there
    // are any invalid controls in this form.
    bool checkInvalidControlsAndCollectUnhandled(Vector<GCPersistent<ValidatedFormListedElement>>&);

    NODELETE HTMLElement* elementFromPastNamesMap(const AtomString&) const;
    void addToPastNamesMap(FormAssociatedElement&, const AtomString& pastName);
#if ASSERT_ENABLED
    void assertItemCanBeInPastNamesMap(FormAssociatedElement&) const;
#endif
    void removeFromPastNamesMap(FormAssociatedElement&);

    bool matchesValidPseudoClass() const final;
    bool matchesInvalidPseudoClass() const final;

    void resetListedFormControlElements();

    HTMLFormControlElement* findSubmitButton(HTMLFormControlElement* submitter, bool needButtonActivation);

    FormSubmission::Attributes m_attributes;
    HashMap<AtomString, GCWeak<HTMLElement, WeakPtrImplWithEventTargetData>> m_pastNamesMap;

    RadioButtonGroups m_radioButtonGroups;
    mutable GCWeak<HTMLFormControlElement, WeakPtrImplWithEventTargetData> m_defaultButton;

    Vector<GCWeak<HTMLElement, WeakPtrImplWithEventTargetData>> m_listedElements;
    Vector<GCWeak<HTMLImageElement, WeakPtrImplWithEventTargetData>> m_imageElements;
    GCWeakHashSet<HTMLElement, WeakPtrImplWithEventTargetData> m_invalidFormControls;
    WeakPtr<FormSubmission> m_plannedFormSubmission;
    GCMember<DOMTokenList> m_relList;

    unsigned m_listedElementsBeforeIndex { 0 };
    unsigned m_listedElementsAfterIndex { 0 };

    bool m_wasUserSubmitted { false };
    bool m_isSubmittingOrPreparingForSubmission { false };
    bool m_shouldSubmit { false };

    bool m_isInResetFunction { false };

    bool m_isConstructingEntryList { false };
};

} // namespace WebCore
