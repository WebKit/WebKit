/*
 * Copyright (C) 2008-2024 Apple Inc. All rights reserved.
 * Copyright (C) 2013-2021 Google Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE. 
 */

#include "config.h"
#include "SVGSMILElement.h"

#include "CSSPropertyNames.h"
#include "Document.h"
#include "DocumentPage.h"
#include "Event.h"
#include "EventListener.h"
#include "EventNames.h"
#include "EventSender.h"
#include "FloatConversion.h"
#include "LocalFrameView.h"
#include "NameValidation.h"
#include "NodeName.h"
#include "Page.h"
#include "SMILTimeContainer.h"
#include "SVGDocumentExtensions.h"
#include "SVGElementInlines.h"
#include "SVGElementTypeHelpers.h"
#include "SVGNames.h"
#include "SVGSVGElement.h"
#include "SVGURIReference.h"
#include "SVGUseElement.h"
#include "SVGVisitedElementTracking.h"
#include "XLinkNames.h"
#include <wtf/Borrow.h>
#include <wtf/MathExtras.h>
#include <wtf/RobinHoodHashSet.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/StringToIntegerConversion.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(SVGSMILElement);

static SMILEventSender& smilEventSenderSingleton()
{
    static NeverDestroyed<SMILEventSender> sender;
    return sender;
}

static const AtomString& indefiniteAtom()
{
    static NeverDestroyed<const AtomString> indefiniteValue("indefinite"_s);
    return indefiniteValue;
}

class ConditionEventListener final : public EventListener {
public:
    NODELETE static Ref<ConditionEventListener> create(SVGSMILElement* animation, SVGSMILElement::Condition* condition)
    {
        return adoptRef(*new ConditionEventListener(animation, condition));
    }

    bool operator==(const EventListener& other) const final;
    
    NODELETE void disconnectAnimation()
    {
        m_animation = nullptr;
    }

private:
    ConditionEventListener(SVGSMILElement* animation, SVGSMILElement::Condition* condition) 
        : EventListener(ConditionEventListenerType)
        , m_animation(animation)
        , m_condition(condition) 
    {
    }

    void handleEvent(ScriptExecutionContext&, Event&) final;

    WeakPtr<SVGSMILElement, WeakPtrImplWithEventTargetData> m_animation;
    SVGSMILElement::Condition* m_condition;
};

bool ConditionEventListener::operator==(const EventListener& listener) const
{
    if (auto* conditionEventListener = dynamicDowncast<ConditionEventListener>(listener))
        return m_animation == conditionEventListener->m_animation && m_condition == conditionEventListener->m_condition;
    return false;
}

void ConditionEventListener::handleEvent(ScriptExecutionContext&, Event& event)
{
    RefPtr animation = m_animation.get();
    if (!animation)
        return;

    if (m_condition->m_repeats >= 0) {
        RefPtr sourceElement = dynamicDowncast<SVGSMILElement>(event.target());
        if (!sourceElement || sourceElement->lastDispatchedRepeatIteration() != static_cast<unsigned>(m_condition->m_repeats))
            return;
    }

    animation->addInstanceTime(m_condition->m_beginOrEnd, animation->elapsed() + m_condition->m_offset);
}

SVGSMILElement::Condition::Condition(Type type, BeginOrEnd beginOrEnd, const String& baseID, const AtomString& name, SMILTime offset, int repeats)
    : m_type(type)
    , m_beginOrEnd(beginOrEnd)
    , m_baseID(baseID)
    , m_name(name)
    , m_offset(offset)
    , m_repeats(repeats) 
{
}
    
SVGSMILElement::SVGSMILElement(const QualifiedName& tagName, Document& doc, const SVGPropertyRegistry& propertyRegistry)
    : SVGElement(tagName, doc, propertyRegistry)
    , m_attributeName(anyQName())
{
}

SVGSMILElement::~SVGSMILElement()
{
    clearResourceReferences();
    smilEventSenderSingleton().cancelEvent(*this);
    disconnectConditions();
    if (RefPtr timeContainer = m_timeContainer; timeContainer && m_targetElement && hasValidAttributeName())
        timeContainer->unschedule(this, protect(targetElement()).get(), m_attributeName);
}

void SVGSMILElement::clearResourceReferences()
{
    removeElementReference();
}

void SVGSMILElement::clearTarget()
{
    setTargetElement(nullptr);
}

void SVGSMILElement::buildPendingResource()
{
    clearResourceReferences();

    if (!isConnected()) {
        // Reset the target element if we are no longer in the document.
        setTargetElement(nullptr);
        return;
    }

    Ref treeScopeForReferences = treeScopeForSVGReferences();
    AtomString id;
    RefPtr<Element> target;
    auto& href = getAttribute(SVGNames::hrefAttr, XLinkNames::hrefAttr);
    if (href.isEmpty())
        target = parentElement();
    else {
        auto result = SVGURIReference::targetElementFromIRIString(href.string(), treeScopeForReferences);
        target = WTF::move(result.element);
        id = WTF::move(result.identifier);
    }
    RefPtr svgTarget = target && target->isConnected() ? dynamicDowncast<SVGElement>(*target) : nullptr;

    if (svgTarget != targetElement())
        setTargetElement(svgTarget.get());

    if (!svgTarget) {
        // Do not register as pending if we are already pending this resource.
        if (treeScopeForReferences->isPendingSVGResource(*this, id))
            return;

        if (!id.isEmpty()) {
            treeScopeForReferences->addPendingSVGResource(id, *this);
            ASSERT(hasPendingResources());
        }
    } else
        svgTarget->addReferencingElement(*this);
}

bool SVGSMILElement::hasPresentationalHintsForAttribute(const QualifiedName& name) const
{
    // https://svgwg.org/svg2-draft/styling.html#PresentationAttributes
    if (name == SVGNames::fillAttr)
        return false;
    return StyledElement::hasPresentationalHintsForAttribute(name);
}

inline QualifiedName SVGSMILElement::constructAttributeName() const
{
    auto parseResult = NameValidation::parseQualifiedAttributeName(attributeWithoutSynchronization(SVGNames::attributeNameAttr));
    if (parseResult.hasException())
        return anyQName();

    auto [prefix, localName] = parseResult.releaseReturnValue();

    if (prefix.isNull())
        return { nullAtom(), localName, nullAtom() };

    auto namespaceURI = lookupNamespaceURI(prefix);
    if (namespaceURI.isEmpty())
        return anyQName();

    return { nullAtom(), localName, namespaceURI };
}

inline void SVGSMILElement::updateAttributeName()
{
    setAttributeName(constructAttributeName());
}

static inline void clearTimesWithDynamicOrigins(Vector<SMILTimeWithOrigin>& timeList)
{
    timeList.removeAllMatching([] (const SMILTimeWithOrigin& time) {
        return time.originIsScript();
    });
}

void SVGSMILElement::clearInstanceTimesForRewind(SMILTime rewindTime)
{
    // SMIL 3.0, "Resetting element state": rewinding the time container replays it from zero,
    // which discards instance times created by DOM method calls. The begin of the current
    // interval is kept when the rewind lands inside the interval, so an active animation
    // stays active across the rewind.
    auto keptBegin = m_intervalBegin.isFinite() && m_intervalBegin <= rewindTime ? m_intervalBegin : SMILTime::unresolved();
    m_beginTimes.removeAllMatching([&](const SMILTimeWithOrigin& time) {
        return time.originIsScript() && time.time() != keptBegin;
    });
    clearTimesWithDynamicOrigins(m_endTimes);
}

void SVGSMILElement::reset()
{
    stopAnimation(protect(targetElement()).get());

    m_activeState = Inactive;
    m_previousActiveState = Inactive;
    m_isWaitingForFirstInterval = true;
    m_intervalBegin = SMILTime::unresolved();
    m_intervalEnd = SMILTime::unresolved();
    m_previousIntervalBegin = SMILTime::unresolved();
    m_lastPercent = 0;
    m_lastRepeat = 0;
    m_nextProgressTime = 0;
    m_pendingRepeatIterations.clear();
    m_lastDispatchedRepeatIteration = 0;
    resolveFirstInterval();
}

Node::NeedsPostConnectionSteps SVGSMILElement::insertionSteps(InsertionType insertionType, ContainerNode& parentOfInsertedTree)
{
    SVGElement::insertionSteps(insertionType, parentOfInsertedTree);
    if (!insertionType.connectedToDocument)
        return NeedsPostConnectionSteps::No;

    // Verify we are not in <use> instance tree.
    ASSERT(!isInShadowTree() || !is<SVGUseElement>(shadowHost()));

    updateAttributeName();

    RefPtr owner = ownerSVGElement();
    if (!owner)
        return NeedsPostConnectionSteps::No;

    m_timeContainer = owner->timeContainer();
    timeContainer()->setDocumentOrderIndexesDirty();

    // "If no attribute is present, the default begin value (an offset-value of 0) must be evaluated."
    if (!hasAttributeWithoutSynchronization(SVGNames::beginAttr))
        m_beginTimes.append(SMILTimeWithOrigin());

    if (m_isWaitingForFirstInterval)
        resolveFirstInterval();

    if (RefPtr timeContainer = m_timeContainer)
        timeContainer->notifyIntervalsChanged();

    return NeedsPostConnectionSteps::Yes;
}

void SVGSMILElement::postConnectionSteps()
{
    SVGElement::postConnectionSteps();
    buildPendingResource();
}

void SVGSMILElement::removingSteps(RemovalType removalType, ContainerNode& oldParentOfRemovedTree)
{
    if (removalType.disconnectedFromDocument) {
        clearResourceReferences();
        disconnectConditions();
        setTargetElement(nullptr);
        setAttributeName(anyQName());
        animationAttributeChanged();
        setInactive();
        m_timeContainer = nullptr;
    }

    SVGElement::removingSteps(removalType, oldParentOfRemovedTree);
}

bool SVGSMILElement::hasValidAttributeName() const
{
    return attributeName() != anyQName();
}

SMILTime SVGSMILElement::parseOffsetValue(StringView data)
{
    bool ok;
    double result = 0;
    auto parse = data.trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
    if (parse.endsWith('h'))
        result = parse.left(parse.length() - 1).toDouble(ok) * 60 * 60;
    else if (parse.endsWith("min"_s))
        result = parse.left(parse.length() - 3).toDouble(ok) * 60;
    else if (parse.endsWith("ms"_s))
        result = parse.left(parse.length() - 2).toDouble(ok) / 1000;
    else if (parse.endsWith('s'))
        result = parse.left(parse.length() - 1).toDouble(ok);
    else
        result = parse.toDouble(ok);
    if (!ok || !SMILTime(result).isFinite())
        return SMILTime::unresolved();
    return result;
}
    
SMILTime SVGSMILElement::parseClockValue(StringView data)
{
    if (data.isNull())
        return SMILTime::unresolved();

    auto parse = data.trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
    if (parse == indefiniteAtom())
        return SMILTime::indefinite();

    // SMIL Seconds must be 2DIGIT ("." DIGIT+)? per the spec.
    auto hasValidSecondsFormat = [](const StringView& seconds) {
        if (seconds.length() < 2 || !isASCIIDigit(seconds[0]) || !isASCIIDigit(seconds[1]))
            return false;
        if (seconds.length() > 2 && (seconds[2] != '.' || seconds.length() < 4))
            return false;
        return true;
    };

    double result = 0;
    size_t doublePointOne = parse.find(':');
    size_t doublePointTwo = doublePointOne != notFound ? parse.find(':', doublePointOne + 1) : notFound;
    if (doublePointOne != notFound && doublePointTwo != notFound) {
        // Full-clock-value: Hours ":" Minutes ":" Seconds ("." Fraction)?
        // Hours is DIGIT+ (one or more digits), Minutes and Seconds are 2DIGIT.
        if (!doublePointOne || doublePointTwo != doublePointOne + 3)
            return SMILTime::unresolved();
        auto hours = parseInteger<unsigned>(parse.left(doublePointOne));
        auto minutes = parseInteger<uint8_t>(parse.substring(doublePointOne + 1, 2));
        auto secondsString = parse.substring(doublePointTwo + 1);
        if (!hasValidSecondsFormat(secondsString))
            return SMILTime::unresolved();
        auto seconds = parseNumber(secondsString);
        if (!hours || !minutes || *minutes > 59 || !seconds || *seconds >= 60)
            return SMILTime::unresolved();
        result = static_cast<double>(*hours) * 60 * 60 + *minutes * 60 + *seconds;
    } else if (doublePointOne == 2 && doublePointTwo == notFound && parse.length() >= 5) {
        // Partial-clock-value: Minutes ":" Seconds ("." Fraction)?
        auto minutes = parseInteger<uint8_t>(parse.left(2));
        auto secondsString = parse.substring(3);
        if (!hasValidSecondsFormat(secondsString))
            return SMILTime::unresolved();
        auto seconds = parseNumber(secondsString);
        if (!minutes || *minutes > 59 || !seconds || *seconds >= 60)
            return SMILTime::unresolved();
        result = *minutes * 60 + *seconds;
    } else
        return parseOffsetValue(parse);
    if (!SMILTime(result).isFinite())
        return SMILTime::unresolved();
    return result;
}
    
// The reverse solidus escapes the next character within Id-values and Event-symbols, so an escaped '.', '+' or
// '-' is an ordinary token character rather than a separator or offset sign.
static size_t findUnescapedCharacter(StringView string, char16_t target)
{
    for (size_t i = 0; i < string.length(); ++i) {
        if (string[i] == '\\')
            ++i;
        else if (string[i] == target)
            return i;
    }

    return notFound;
}

static String removeBackslashEscapes(StringView string)
{
    auto backslash = string.find('\\');
    if (backslash == notFound)
        return string.toString();

    StringBuilder result;
    result.reserveCapacity(string.length());

    size_t runStart = 0;
    while (backslash != notFound) {
        result.append(string.substring(runStart, backslash - runStart));
        runStart = backslash + 1;
        backslash = string.find('\\', runStart + 1);
    }

    result.append(string.substring(runStart));
    return result.toString();
}

bool SVGSMILElement::parseCondition(StringView value, BeginOrEnd beginOrEnd)
{
    auto parseString = value.trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
    
    double sign = 1.;
    size_t pos = findUnescapedCharacter(parseString, '+');
    if (pos == notFound) {
        pos = findUnescapedCharacter(parseString, '-');
        if (pos != notFound)
            sign = -1.;
    }
    StringView conditionString;
    SMILTime offset = 0;
    if (pos == notFound)
        conditionString = parseString;
    else {
        conditionString = parseString.left(pos).trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
        auto offsetString = parseString.substring(pos + 1).trim(isUnicodeCompatibleASCIIWhitespace<char16_t>);
        offset = parseOffsetValue(offsetString);
        if (offset.isUnresolved())
            return false;
        offset = offset * sign;
    }
    if (conditionString.isEmpty())
        return false;

    // SMIL accessKey() (accesskey() in SMIL 2 and later) is not supported. Reject it in any case,
    // so the rest of the list still applies.
    if (conditionString.startsWithIgnoringASCIICase("accesskey("_s))
        return false;

    // Find the first dot not escaped by a backslash (e.g., "my\.anim.end").
    size_t dotPosition = findUnescapedCharacter(conditionString, '.');

    StringView baseID;
    StringView nameView;
    if (dotPosition == notFound)
        nameView = conditionString;
    else {
        baseID = conditionString.left(dotPosition);
        nameView = conditionString.substring(dotPosition + 1);
    }
    if (nameView.isEmpty())
        return false;

    AtomString nameString;
    Condition::Type type;
    int repeats = -1;
    if (nameView.startsWith("repeat("_s) && nameView.endsWith(')')) {
        // FIXME: For repeat events we just need to add the data carrying TimeEvent class and fire the events at appropriate times (webkit.org/b/313717).
        auto parsedRepeat = parseInteger<unsigned>(nameView.substring(7, nameView.length() - 8));
        if (!parsedRepeat)
            return false;
        // FIXME: By assigning an unsigned to a signed, this can turn large integers into negative numbers.
        repeats = *parsedRepeat;
        nameString = eventNames().repeatEventEvent;
        type = Condition::Type::EventBase;
    } else if (nameView == "begin"_s || nameView == "end"_s) {
        if (baseID.isEmpty())
            return false;
        type = Condition::Type::Syncbase;
        nameString = nameView.toAtomString();
    } else {
        type = Condition::Type::EventBase;
        nameString = nameView.contains('\\') ? AtomString { removeBackslashEscapes(nameView) } : nameView.toAtomString();
    }
    
    // Remove backslash escapes from the element ID (e.g., "my\.anim" → "my.anim", "my\-anim" → "my-anim").
    auto resolvedBaseID = removeBackslashEscapes(baseID);

    m_conditions.append(Condition(type, beginOrEnd, WTF::move(resolvedBaseID), WTF::move(nameString), offset, repeats));

    if (type == Condition::Type::EventBase && beginOrEnd == End)
        m_hasEndEventConditions = true;

    return true;
}

void SVGSMILElement::parseBeginOrEnd(StringView parseString, BeginOrEnd beginOrEnd)
{
    Vector<SMILTimeWithOrigin>& timeList = beginOrEnd == Begin ? m_beginTimes : m_endTimes;
    if (beginOrEnd == End)
        m_hasEndEventConditions = false;
    HashSet<double> existing;
    for (auto& time : timeList)
        existing.add(time.time().value());
    for (auto string : parseString.split(';')) {
        SMILTime value = parseClockValue(string);
        if (value.isUnresolved())
            parseCondition(string, beginOrEnd);
        else if (!existing.contains(value.value()))
            timeList.append(SMILTimeWithOrigin(value, SMILTimeWithOrigin::ParserOrigin));
    }
    std::sort(timeList.begin(), timeList.end());
}

bool SVGSMILElement::isSupportedAttribute(const QualifiedName& attrName)
{
    static NeverDestroyed supportedAttributes = MemoryCompactLookupOnlyRobinHoodHashSet<QualifiedName> {
        SVGNames::beginAttr,
        SVGNames::endAttr,
        SVGNames::durAttr,
        SVGNames::repeatDurAttr,
        SVGNames::repeatCountAttr,
        SVGNames::minAttr,
        SVGNames::maxAttr,
        SVGNames::attributeNameAttr,
        SVGNames::hrefAttr,
        XLinkNames::hrefAttr,
    };
    return supportedAttributes.get().contains<SVGAttributeHashTranslator>(attrName);
}

void SVGSMILElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    SVGElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);

    switch (name.nodeName()) {
    case AttributeNames::beginAttr:
        if (!m_conditions.isEmpty()) {
            disconnectConditions();
            m_conditions.clear();
            parseBeginOrEnd(attributeWithoutSynchronization(SVGNames::endAttr), End);
        }
        parseBeginOrEnd(newValue, Begin);
        if (isConnected())
            connectConditions();
        break;
    case AttributeNames::endAttr:
        if (!m_conditions.isEmpty()) {
            disconnectConditions();
            m_conditions.clear();
            parseBeginOrEnd(attributeWithoutSynchronization(SVGNames::beginAttr), Begin);
        }
        parseBeginOrEnd(newValue, End);
        if (isConnected())
            connectConditions();
        break;
    case AttributeNames::onendAttr:
        setAttributeEventListener(eventNames().endEventEvent, name, newValue);
        break;
    case AttributeNames::onbeginAttr:
        setAttributeEventListener(eventNames().beginEventEvent, name, newValue);
        break;
    case AttributeNames::onrepeatAttr:
        setAttributeEventListener(eventNames().repeatEventEvent, name, newValue);
        break;
    default:
        break;
    }
}

void SVGSMILElement::svgAttributeChanged(const QualifiedName& attrName)
{
    if (!isSupportedAttribute(attrName)) {
        SVGElement::svgAttributeChanged(attrName);
        return;
    }

    switch (attrName.nodeName()) {
    case AttributeNames::durAttr:
        m_cachedDur = invalidCachedTime;
        break;
    case AttributeNames::repeatDurAttr:
        m_cachedRepeatDur = invalidCachedTime;
        break;
    case AttributeNames::repeatCountAttr:
        m_cachedRepeatCount = invalidCachedTime;
        break;
    case AttributeNames::minAttr:
        m_cachedMin = invalidCachedTime;
        break;
    case AttributeNames::maxAttr:
        m_cachedMax = invalidCachedTime;
        break;
    case AttributeNames::attributeNameAttr:
        updateAttributeName();
        setInactive();
        break;
    case AttributeNames::hrefAttr:
    case AttributeNames::XLink::hrefAttr: {
        InstanceInvalidationGuard guard(*this);
        buildPendingResource();
        setInactive();
        break;
    }
    case AttributeNames::beginAttr:
        if (isConnected())
            listChanged(Begin, elapsed());
        setInactive();
        break;
    case AttributeNames::endAttr:
        if (isConnected())
            listChanged(End, elapsed());
        setInactive();
        break;
    default:
        break;
    }
    animationAttributeChanged();
}

inline RefPtr<Element> SVGSMILElement::eventBaseFor(const Condition& condition)
{
    return condition.m_baseID.isEmpty() ? RefPtr<Element> { targetElement() } : protect(treeScope())->getElementById(condition.m_baseID);
}

void SVGSMILElement::connectConditions()
{
    if (m_conditionsConnected)
        disconnectConditions();
    m_conditionsConnected = true;
    for (auto& condition : borrow(m_conditions).get()) {
        if (condition.m_type == Condition::Type::EventBase) {
            ASSERT(!condition.m_syncbase);
            RefPtr eventBase = eventBaseFor(condition);
            if (!eventBase)
                continue;
            ASSERT(!condition.m_eventListener);
            condition.m_eventListener = ConditionEventListener::create(this, &condition);
            eventBase->addEventListener(condition.m_name, *condition.m_eventListener);
        } else if (condition.m_type == Condition::Type::Syncbase) {
            ASSERT(!condition.m_baseID.isEmpty());
            condition.m_syncbase = protect(treeScope())->getElementById(condition.m_baseID);
            if (!condition.m_syncbase)
                continue;
            RefPtr svgSMILElement = dynamicDowncast<SVGSMILElement>(*condition.m_syncbase);
            if (!svgSMILElement) {
                condition.m_syncbase = nullptr;
                continue;
            }
            svgSMILElement->addTimeDependent(this);
        }
    }
}

void SVGSMILElement::disconnectConditions()
{
    if (!m_conditionsConnected)
        return;
    m_conditionsConnected = false;
    for (auto& condition : borrow(m_conditions).get()) {
        if (condition.m_type == Condition::Type::EventBase) {
            ASSERT(!condition.m_syncbase);
            if (!condition.m_eventListener)
                continue;
            // Note: It's a memory optimization to try to remove our condition
            // event listener, but it's not guaranteed to work, since we have
            // no guarantee that eventBaseFor() will be able to find our condition's
            // original eventBase. So, we also have to disconnect ourselves from
            // our condition event listener, in case it later fires.
            RefPtr eventBase = eventBaseFor(condition);
            if (eventBase)
                eventBase->removeEventListener(condition.m_name, protect(*condition.m_eventListener), { .capture = false });
            protect(condition.m_eventListener)->disconnectAnimation();
            condition.m_eventListener = nullptr;
        } else if (condition.m_type == Condition::Type::Syncbase) {
            if (condition.m_syncbase)
                protect(downcast<SVGSMILElement>(condition.m_syncbase))->removeTimeDependent(this);
        }
        condition.m_syncbase = nullptr;
    }
}

void SVGSMILElement::setAttributeName(const QualifiedName& attributeName)
{
    if (RefPtr timeContainer = m_timeContainer; timeContainer && m_targetElement && m_attributeName != attributeName) {
        if (hasValidAttributeName())
            timeContainer->unschedule(this, protect(targetElement()).get(), m_attributeName);
        m_attributeName = attributeName;
        if (hasValidAttributeName())
            timeContainer->schedule(this, protect(targetElement()).get(), m_attributeName);
    } else
        m_attributeName = attributeName;

    // Only clear the animated type, if we had a target before.
    if (RefPtr targetElement = m_targetElement.get())
        stopAnimation(targetElement.get());
}

void SVGSMILElement::setTargetElement(SVGElement* target)
{
    RefPtr oldTarget = m_targetElement.get();

    if (RefPtr timeContainer = m_timeContainer; timeContainer && hasValidAttributeName()) {
        if (oldTarget)
            timeContainer->unschedule(this, oldTarget.get(), m_attributeName);
        if (target)
            timeContainer->schedule(this, target, m_attributeName);
    }

    // disconnectConditions() must run while m_targetElement still points at the old target, since
    // eventBaseFor() resolves element-relative conditions against targetElement().
    if (oldTarget)
        disconnectConditions();

    // If the animation state is not Inactive, always reset to a clear state before leaving the old target element.
    if (m_activeState != Inactive)
        endedActiveInterval();

    // Publish the new target before stopAnimation() below, which can run author script synchronously
    // (e.g. a <use> load event fired while reverting the old target's animated href). If script
    // re-enters setAttributeName()/setTargetElement() it must derive its schedule keys from a target
    // that matches what we just registered in the time container, otherwise the map desyncs and a
    // later unschedule() looks up a key that was never inserted.
    m_targetElement = target;

    // Clear values that may depend on the previous target.
    if (oldTarget)
        stopAnimation(oldTarget.get());
}

SMILTime SVGSMILElement::elapsed() const
{
    return m_timeContainer ? protect(m_timeContainer)->elapsed() : 0;
}

bool SVGSMILElement::isFrozen() const
{
    return m_activeState == Frozen;
}
    
SVGSMILElement::Restart SVGSMILElement::restart() const
{    
    static NeverDestroyed<const AtomString> never("never"_s);
    static NeverDestroyed<const AtomString> whenNotActive("whenNotActive"_s);
    const AtomString& value = attributeWithoutSynchronization(SVGNames::restartAttr);
    if (value == never)
        return RestartNever;
    if (value == whenNotActive)
        return RestartWhenNotActive;
    return RestartAlways;
}
    
SVGSMILElement::FillMode SVGSMILElement::fill() const
{   
    static NeverDestroyed<const AtomString> freeze("freeze"_s);
    const AtomString& value = attributeWithoutSynchronization(SVGNames::fillAttr);
    return value == freeze ? FillFreeze : FillRemove;
}
    
SMILTime SVGSMILElement::dur() const
{   
    if (m_cachedDur != invalidCachedTime)
        return m_cachedDur;
    const AtomString& value = attributeWithoutSynchronization(SVGNames::durAttr);
    SMILTime clockValue = parseClockValue(value);
    return m_cachedDur = clockValue <= 0 ? SMILTime::unresolved() : clockValue;
}

SMILTime SVGSMILElement::repeatDur() const
{    
    if (m_cachedRepeatDur != invalidCachedTime)
        return m_cachedRepeatDur;
    const AtomString& value = attributeWithoutSynchronization(SVGNames::repeatDurAttr);
    SMILTime clockValue = parseClockValue(value);
    m_cachedRepeatDur = clockValue <= 0 ? SMILTime::unresolved() : clockValue;
    return m_cachedRepeatDur;
}
    
// So a count is not really a time but let just all pretend we did not notice.
SMILTime SVGSMILElement::repeatCount() const
{    
    if (m_cachedRepeatCount != invalidCachedTime)
        return m_cachedRepeatCount;
    const AtomString& value = attributeWithoutSynchronization(SVGNames::repeatCountAttr);
    if (value.isNull())
        return SMILTime::unresolved();

    if (value == indefiniteAtom())
        return SMILTime::indefinite();
    bool ok;
    double result = value.string().toDouble(&ok);
    return m_cachedRepeatCount = (ok && result > 0 && std::isfinite(result)) ? result : SMILTime::unresolved();
}

SMILTime SVGSMILElement::maxValue() const
{    
    if (m_cachedMax != invalidCachedTime)
        return m_cachedMax;
    const AtomString& value = attributeWithoutSynchronization(SVGNames::maxAttr);
    SMILTime result = parseClockValue(value);
    return m_cachedMax = (result.isUnresolved() || result <= 0) ? SMILTime::indefinite() : result;
}
    
SMILTime SVGSMILElement::minValue() const
{    
    if (m_cachedMin != invalidCachedTime)
        return m_cachedMin;
    const AtomString& value = attributeWithoutSynchronization(SVGNames::minAttr);
    SMILTime result = parseClockValue(value);
    return m_cachedMin = (result.isUnresolved() || result < 0) ? 0 : result;
}
                 
SMILTime SVGSMILElement::simpleDuration() const
{
    return std::min(dur(), SMILTime::indefinite());
}

static void insertSortedAndUnique(Vector<SMILTimeWithOrigin>& list, SMILTimeWithOrigin time)
{
    ASSERT(std::is_sorted(list.begin(), list.end()));
    size_t position = std::lower_bound(list.begin(), list.end(), time) - list.begin();
    // The list is only ordered by time, so entries sharing this time are contiguous
    // starting at `position`. Skip the insertion if the same (time, origin) pair is
    // already present to keep repeated beginElementAt/endElementAt calls from ballooning
    // the list with duplicates.
    for (auto& existing : list.subspan(position)) {
        if (existing.time() != time.time())
            break;
        if (existing.originIsScript() == time.originIsScript())
            return;
    }
    list.insert(position, time);
}

void SVGSMILElement::addInstanceTime(BeginOrEnd beginOrEnd, SMILTime time, SMILTimeWithOrigin::Origin origin)
{
    SMILTime elapsed = this->elapsed();
    if (elapsed.isUnresolved())
        return;
    insertSortedAndUnique(beginOrEnd == Begin ? m_beginTimes : m_endTimes, SMILTimeWithOrigin(time, origin));
    listChanged(beginOrEnd, elapsed);
}

SMILTime SVGSMILElement::findInstanceTime(BeginOrEnd beginOrEnd, SMILTime minimumTime, bool equalsMinimumOK) const
{
    std::span<const SMILTimeWithOrigin> list = beginOrEnd == Begin ? m_beginTimes : m_endTimes;
    if (list.empty())
        return beginOrEnd == Begin ? SMILTime::unresolved() : SMILTime::indefinite();

    // If an equal value is not accepted, return the next bigger item in the list, if any.
    auto predicate = [equalsMinimumOK](const SMILTimeWithOrigin& instanceTime, const SMILTime& time) {
        return equalsMinimumOK ? instanceTime.time() < time : instanceTime.time() <= time;
    };

    auto item = std::lower_bound(list.begin(), list.end(), minimumTime, predicate);

    if (item == list.end())
        return SMILTime::unresolved();

    // The special value "indefinite" does not yield an instance time in the begin list.
    if (item->time().isIndefinite() && beginOrEnd == Begin)
        return SMILTime::unresolved();

    return item->time();
}

SMILTime SVGSMILElement::repeatingDuration() const
{
    // Computing the active duration
    // http://www.w3.org/TR/SMIL2/smil-timing.html#Timing-ComputingActiveDur
    SMILTime repeatCount = this->repeatCount();
    SMILTime repeatDur = this->repeatDur();
    SMILTime simpleDuration = this->simpleDuration();
    if (!simpleDuration || (repeatDur.isUnresolved() && repeatCount.isUnresolved()))
        return simpleDuration;
    SMILTime repeatCountDuration = simpleDuration * repeatCount;
    return std::min(repeatCountDuration, std::min(repeatDur, SMILTime::indefinite()));
}

SMILTime SVGSMILElement::resolveActiveEnd(SMILTime resolvedBegin, SMILTime resolvedEnd) const
{
    // Computing the active duration
    // http://www.w3.org/TR/SMIL2/smil-timing.html#Timing-ComputingActiveDur
    SMILTime preliminaryActiveDuration;
    if (!resolvedEnd.isUnresolved() && dur().isUnresolved() && repeatDur().isUnresolved() && repeatCount().isUnresolved())
        preliminaryActiveDuration = resolvedEnd - resolvedBegin;
    else if (!resolvedEnd.isFinite())
        preliminaryActiveDuration = repeatingDuration();
    else
        preliminaryActiveDuration = std::min(repeatingDuration(), resolvedEnd - resolvedBegin);
    
    SMILTime minValue = this->minValue();
    SMILTime maxValue = this->maxValue();
    if (minValue > maxValue) {
        // Ignore both.
        // http://www.w3.org/TR/2001/REC-smil-animation-20010904/#MinMax
        minValue = 0;
        maxValue = SMILTime::indefinite();
    }
    return resolvedBegin + std::min(maxValue, std::max(minValue, preliminaryActiveDuration));
}

void SVGSMILElement::resolveInterval(bool first, SMILTime& beginResult, SMILTime& endResult) const
{
    // See the pseudocode in http://www.w3.org/TR/SMIL3/smil-timing.html#q90.
    SMILTime beginAfter = first ? -std::numeric_limits<double>::infinity() : m_intervalEnd;
    SMILTime lastIntervalTempEnd = std::numeric_limits<double>::infinity();

    // Defensively bound the walk: a malformed or non-advancing begin/end list must never spin
    // here indefinitely. Falling out leaves the interval unresolved.
    size_t currentIteration = 0;
    // Allow 4x the begin-time count for end-time refinement retries, but never fewer than 1M
    // iterations so small/empty lists driven by dynamic or event-based times aren't capped early.
    size_t maxIterations = std::max<size_t>(m_beginTimes.size() * 4, 1000000);
    while (true) {
        if (currentIteration++ >= maxIterations) [[unlikely]] {
            ASSERT_NOT_REACHED();
            break;
        }
        bool equalsMinimumOK = !first || m_intervalEnd > m_intervalBegin;
        SMILTime tempBegin = findInstanceTime(Begin, beginAfter, equalsMinimumOK);
        if (tempBegin.isUnresolved())
            break;
        SMILTime tempEnd = findInstanceTime(End, tempBegin, true);
        if (!m_endTimes.isEmpty()) {
            if ((first && tempBegin == tempEnd && tempEnd == lastIntervalTempEnd) || (!first && tempEnd == m_intervalEnd))
                tempEnd = findInstanceTime(End, tempBegin, false);
            if (tempEnd.isUnresolved() && !m_hasEndEventConditions)
                break;
        }
        tempEnd = resolveActiveEnd(tempBegin, tempEnd);
        if (!first || tempEnd > SMILTime() || (!tempBegin.value() && !tempEnd.value())) {
            beginResult = tempBegin;
            endResult = tempEnd;
            return;
        }

        beginAfter = tempEnd;
        lastIntervalTempEnd = tempEnd;
    }
    beginResult = SMILTime::unresolved();
    endResult = SMILTime::unresolved();
}
    
void SVGSMILElement::resolveFirstInterval()
{
    SMILTime begin;
    SMILTime end;
    resolveInterval(true, begin, end);
    ASSERT(!begin.isIndefinite());

    if (!begin.isUnresolved() && (begin != m_intervalBegin || end != m_intervalEnd)) {
        m_intervalBegin = begin;
        m_intervalEnd = end;
        notifyDependentsIntervalChanged();
        m_nextProgressTime = std::min(m_nextProgressTime, m_intervalBegin);

        if (RefPtr timeContainer = m_timeContainer)
            timeContainer->notifyIntervalsChanged();
    }
}

bool SVGSMILElement::resolveNextInterval()
{
    SMILTime begin;
    SMILTime end;
    resolveInterval(false, begin, end);
    ASSERT(!begin.isIndefinite());
    
    if (!begin.isUnresolved() && begin != m_intervalBegin) {
        m_intervalBegin = begin;
        m_intervalEnd = end;
        notifyDependentsIntervalChanged();
        m_nextProgressTime = std::min(m_nextProgressTime, m_intervalBegin);
        return true;
    }
    return false;
}

SMILTime SVGSMILElement::nextProgressTime() const
{
    return m_nextProgressTime;
}
    
void SVGSMILElement::listChanged(BeginOrEnd beginOrEnd, SMILTime eventTime)
{
    if (beginOrEnd == Begin)
        beginListChanged(eventTime);
    else
        endListChanged(eventTime);

    m_nextProgressTime = eventTime;
    if (RefPtr timeContainer = m_timeContainer)
        timeContainer->notifyIntervalsChanged();
}

void SVGSMILElement::beginListChanged(SMILTime eventTime)
{
    if (m_isWaitingForFirstInterval) {
        resolveFirstInterval();
        return;
    }

    // Never resolve more than one interval when restart is 'never'.
    if (restart() == RestartNever)
        return;

    SMILTime newBegin = findInstanceTime(Begin, eventTime, true);
    if (!newBegin.isFinite())
        return;

    // If the current interval is still active and already contains the new begin
    // time, a potentially new interval will be picked up during the regular
    // interval update.
    if (newBegin >= m_intervalBegin && eventTime < m_intervalEnd)
        return;

    // Begin time changed, re-resolve the interval.
    SMILTime oldBegin = m_intervalBegin;
    m_intervalEnd = eventTime;
    resolveInterval(false, m_intervalBegin, m_intervalEnd);
    ASSERT(!m_intervalBegin.isUnresolved());
    if (m_intervalBegin == oldBegin)
        return;

    if (m_activeState == Active && m_intervalBegin > eventTime) {
        m_activeState = determineActiveState(eventTime);
        if (m_activeState != Active)
            endedActiveInterval();
    }
    notifyDependentsIntervalChanged();
}

void SVGSMILElement::endListChanged(SMILTime eventTime)
{
    if (m_isWaitingForFirstInterval) {
        resolveFirstInterval();
        return;
    }

    // If we have no resolved interval, or the current interval already ends at or
    // before the indicated time, then a new 'end' instance time will have no effect.
    if (!m_intervalBegin.isFinite() || m_intervalEnd <= eventTime)
        return;

    SMILTime newEnd = findInstanceTime(End, m_intervalBegin, false);
    if (newEnd >= m_intervalEnd)
        return;

    newEnd = resolveActiveEnd(m_intervalBegin, newEnd);
    if (newEnd == m_intervalEnd)
        return;

    m_intervalEnd = newEnd;
    notifyDependentsIntervalChanged();
}

void SVGSMILElement::checkRestart(SMILTime elapsed)
{
    ASSERT(!m_isWaitingForFirstInterval);
    ASSERT(elapsed >= m_intervalBegin);

    Restart restart = this->restart();
    if (restart == RestartNever)
        return;

    if (elapsed < m_intervalEnd) {
        if (restart != RestartAlways)
            return;
        SMILTime nextBegin = findInstanceTime(Begin, m_intervalBegin, false);
        if (nextBegin < m_intervalEnd) {
            m_intervalEnd = nextBegin;
            notifyDependentsIntervalChanged();
        }
    }

    if (elapsed >= m_intervalEnd)
        resolveNextInterval();
}

void SVGSMILElement::seekToIntervalCorrespondingToTime(SMILTime elapsed)
{
    ASSERT(!m_isWaitingForFirstInterval);
    ASSERT(elapsed >= m_intervalBegin);

    // Manually seek from interval to interval, just as if the animation would run regulary.
    // Defensively bound the walk so a non-advancing interval list can't spin here indefinitely.
    // Falling out simply stops seeking at the current interval.
    size_t currentIteration = 0;
    // Allow 4x the begin-time count for end-time refinement retries, but never fewer than 1M
    // iterations so small/empty lists driven by dynamic or event-based times aren't capped early.
    size_t maxIterations = std::max<size_t>(m_beginTimes.size() * 4, 1000000);
    while (true) {
        if (currentIteration++ >= maxIterations) [[unlikely]] {
            ASSERT_NOT_REACHED();
            return;
        }
        // Figure out the next value in the begin time list after the current interval begin.
        SMILTime nextBegin = findInstanceTime(Begin, m_intervalBegin, false);

        // If the 'nextBegin' time is unresolved (eg. just one defined interval), we're done seeking.
        if (nextBegin.isUnresolved())
            return;

        // If the 'nextBegin' time is larger than or equal to the current interval end time, we're done seeking.
        // If the 'elapsed' time is smaller than the next begin interval time, we're done seeking.
        if (nextBegin < m_intervalEnd && elapsed >= nextBegin) {
            // End current interval, and start a new interval from the 'nextBegin' time.
            m_intervalEnd = nextBegin;
            if (!resolveNextInterval())
                break;
            continue;
        }

        // If the desired 'elapsed' time is past the current interval, advance to the next.
        if (elapsed >= m_intervalEnd) {
            if (!resolveNextInterval())
                break;
            continue;
        }

        return;
    }
}

float SVGSMILElement::calculateAnimationPercentAndRepeat(SMILTime elapsed, unsigned& repeat) const
{
    SMILTime simpleDuration = this->simpleDuration();
    repeat = 0;
    if (simpleDuration.isIndefinite()) {
        repeat = 0;
        return 0.f;
    }
    if (!simpleDuration) {
        repeat = 0;
        return 1.f;
    }
    ASSERT(m_intervalBegin.isFinite());
    ASSERT(simpleDuration.isFinite());
    SMILTime activeTime = elapsed - m_intervalBegin;
    SMILTime repeatingDuration = this->repeatingDuration();

    // Clamp the page-controlled repeat count to prevent overflow.
    if ((elapsed >= m_intervalEnd && !repeatingDuration.isIndefinite()) || activeTime > repeatingDuration) {
        repeat = clampTo<unsigned>(repeatingDuration.value() / simpleDuration.value());
        if (repeat && !fmod(repeatingDuration.value(), simpleDuration.value()))
            --repeat;
    } else
        repeat = clampTo<unsigned>(activeTime.value() / simpleDuration.value());

    double percent;
    if (elapsed >= m_intervalEnd || activeTime > repeatingDuration) {
        double lastActiveDuration = elapsed >= m_intervalEnd ? m_intervalEnd.value() - m_intervalBegin.value() : repeatingDuration.value();
        percent = lastActiveDuration / simpleDuration.value();
        percent = percent - floor(percent);
        if (percent < std::numeric_limits<float>::epsilon() || 1 - percent < std::numeric_limits<float>::epsilon())
            percent = 1.0f;
    } else {
        SMILTime simpleTime = fmod(activeTime.value(), simpleDuration.value());
        percent = simpleTime.value() / simpleDuration.value();
    }

    return narrowPrecisionToFloat(percent);
}
    
SMILTime SVGSMILElement::calculateNextProgressTime(SMILTime elapsed) const
{
    if (m_timeContainer && m_activeState == Active) {
        // If duration is indefinite the value does not actually change over time. Same is true for <set>.
        SMILTime simpleDuration = this->simpleDuration();
        if (simpleDuration.isIndefinite() || hasTagName(SVGNames::setTag)) {
            SMILTime repeatingDurationEnd = m_intervalBegin + repeatingDuration();
            // We are supposed to do freeze semantics when repeating ends, even if the element is still active. 
            // Take care that we get a timer callback at that point.
            if (elapsed < repeatingDurationEnd && repeatingDurationEnd < m_intervalEnd && repeatingDurationEnd.isFinite())
                return repeatingDurationEnd;
            return m_intervalEnd;
        } 
        return elapsed + m_timeContainer->animationFrameDelay();
    }
    return m_intervalBegin >= elapsed ? m_intervalBegin : SMILTime::unresolved();
}
    
SVGSMILElement::ActiveState SVGSMILElement::determineActiveState(SMILTime elapsed) const
{
    if (elapsed >= m_intervalBegin && elapsed < m_intervalEnd)
        return Active;

    return fill() == FillFreeze ? Frozen : Inactive;
}
    
bool SVGSMILElement::isContributing(SMILTime elapsed) const 
{ 
    // Animation does not contribute during the active time if it is past its repeating duration and has fill=remove.
    return (m_activeState == Active && (fill() == FillFreeze || elapsed <= m_intervalBegin + repeatingDuration())) || m_activeState == Frozen;
}
    
void SVGSMILElement::updateIntervalForProgress(SMILTime elapsed, bool seekToTime)
{
    ASSERT(m_timeContainer);

    if (!m_conditionsConnected)
        connectConditions();

    // Remember the state at the start of the frame so progress() can fire begin/end events for
    // whatever transition happens now.
    m_previousActiveState = m_activeState;

    if (!m_intervalBegin.isFinite()) {
        m_progressDisposition = ProgressDisposition::NotContributing;
        return;
    }

    // The interval hasn't begun yet: keep the current (frozen or inactive) state.
    if (elapsed < m_intervalBegin) {
        m_progressDisposition = ProgressDisposition::BeforeInterval;
        return;
    }

    m_previousIntervalBegin = m_intervalBegin;

    if (m_isWaitingForFirstInterval) {
        m_isWaitingForFirstInterval = false;
        resolveFirstInterval();
    }

    if (seekToTime) {
        seekToIntervalCorrespondingToTime(elapsed);
        if (elapsed < m_intervalBegin) {
            // elapsed is not within an interval.
            m_progressDisposition = ProgressDisposition::NotContributing;
            return;
        }
    }

    // Resolve the current interval before progress() computes the animation percent. checkRestart()
    // may end the current interval and start a new one; computing the percent afterwards (in
    // progress(), against the resolved interval) ensures a just-restarted interval yields ~0 rather
    // than the previous interval's end value. See https://bugs.webkit.org/show_bug.cgi?id=196596
    checkRestart(elapsed);

    m_activeState = determineActiveState(elapsed);
    m_progressDisposition = ProgressDisposition::Resolved;
}

bool SVGSMILElement::progress(SMILTime elapsed, SVGSMILElement& firstAnimation, bool seekToTime)
{
    ASSERT(m_timeContainer);
    ASSERT(m_isWaitingForFirstInterval || m_intervalBegin.isFinite());

    // The interval and active state for this frame were resolved by updateIntervalForProgress(),
    // which runs for every scheduled animation before they are sorted by priority.
    switch (m_progressDisposition) {
    case ProgressDisposition::NotContributing:
        // Either the interval is unresolved (m_intervalBegin is unresolved) or a seek landed before
        // the interval began; in both cases m_intervalBegin is the next time worth revisiting.
        m_nextProgressTime = m_intervalBegin;
        return false;

    case ProgressDisposition::BeforeInterval: {
        ASSERT(m_activeState != Active);
        bool isFrozen = (m_activeState == Frozen);
        if (isFrozen) {
            if (this == &firstAnimation)
                startAnimation();
            if (std::exchange(m_needsAnimationRevalidation, false))
                startedActiveInterval();
            updateAnimation(m_lastPercent, m_lastRepeat);
        }
        m_nextProgressTime = m_intervalBegin;
        // If the animation is frozen, it's still contributing.
        return isFrozen;
    }

    case ProgressDisposition::Resolved:
        break;
    }

    // Compute the percent/repeat against the interval resolved by updateIntervalForProgress().
    unsigned repeat = 0;
    float percent = 0;
    if (elapsed < m_intervalBegin) {
        // checkRestart() advanced us to an interval that begins in the future (a gap between
        // intervals); a frozen element holds its last value until that interval begins.
        percent = m_lastPercent;
        repeat = m_lastRepeat;
    } else
        percent = calculateAnimationPercentAndRepeat(elapsed, repeat);

    ActiveState oldActiveState = m_previousActiveState;
    bool animationIsContributing = isContributing(elapsed);

    if (animationIsContributing) {
        // Only start the animation of the lowest priority animation that animates and contributes to a particular element/attribute pair.
        if (this == &firstAnimation)
            startAnimation();

        if (std::exchange(m_needsAnimationRevalidation, false) || oldActiveState == Inactive)
            startedActiveInterval();

        // Only send repeat events here during normal animation run.
        // When seekToTime is true, all repeat events are handled in the seekToTime block below.
        if (!seekToTime && repeat && repeat != m_lastRepeat) {
            m_pendingRepeatIterations.append(repeat);
            smilEventSenderSingleton().dispatchEventSoon(*this, eventNames().repeatEventEvent);
        }

        updateAnimation(percent, repeat);
        m_lastPercent = percent;
        m_lastRepeat = repeat;
    }

    if (oldActiveState == Active && m_activeState != Active) {
        smilEventSenderSingleton().dispatchEventSoon(*this, eventNames().endEventEvent);
        endedActiveInterval();
        if (m_activeState != Frozen)
            stopAnimation(protect(targetElement()).get());
    } else if (oldActiveState != Active && m_activeState == Active)
        smilEventSenderSingleton().dispatchEventSoon(*this, eventNames().beginEventEvent);

    // Triggering all the pending events if the animation timeline is changed.
    // Handle repeat events entirely here when seeking.
    if (seekToTime) {
        if (m_activeState == Inactive || m_activeState == Frozen)
            smilEventSenderSingleton().dispatchEventSoon(*this, eventNames().endEventEvent);

        // Coalesce the skipped repeat iterations into a single event instead of one per interval.
        if (repeat > 1 || (repeat && m_activeState == Inactive)) {
            m_pendingRepeatIterations.append(repeat);
            smilEventSenderSingleton().dispatchEventSoon(*this, eventNames().repeatEventEvent);
        }
    }

    m_nextProgressTime = calculateNextProgressTime(elapsed);
    return animationIsContributing;
}
    
void SVGSMILElement::notifyDependentsIntervalChanged()
{
    ASSERT(m_intervalBegin.isFinite());

    static NeverDestroyed<SVGVisitedElementTracking::VisitedSet> s_visitedSet;

    SVGVisitedElementTracking recursionTracking(s_visitedSet);
    if (recursionTracking.isVisiting(*this))
        return;

    SVGVisitedElementTracking::Scope recursionScope(recursionTracking, *this);

    for (Ref dependent : m_timeDependents)
        dependent->createInstanceTimesFromSyncbase(this);
}
    
void SVGSMILElement::createInstanceTimesFromSyncbase(SVGSMILElement* syncbase)
{
    // FIXME: To be really correct, this should handle updating exising interval by changing 
    // the associated times instead of creating new ones.
    for (auto& condition : m_conditions) {
        if (condition.m_type == Condition::Type::Syncbase && condition.m_syncbase == syncbase) {
            ASSERT(condition.m_name == "begin"_s || condition.m_name == "end"_s);
            // No nested time containers in SVG, no need for crazy time space conversions. Phew!
            SMILTime time = 0;
            if (condition.m_name == "begin"_s)
                time = syncbase->m_intervalBegin + condition.m_offset;
            else
                time = syncbase->m_intervalEnd + condition.m_offset;
            if (!time.isFinite())
                continue;
            addInstanceTime(condition.m_beginOrEnd, time);
        }
    }
}
    
void SVGSMILElement::addTimeDependent(SVGSMILElement* animation)
{
    m_timeDependents.add(*animation);
    if (m_intervalBegin.isFinite())
        animation->createInstanceTimesFromSyncbase(this);
}
    
void SVGSMILElement::removeTimeDependent(SVGSMILElement* animation)
{
    m_timeDependents.remove(*animation);
}

void SVGSMILElement::beginByLinkActivation()
{
    addInstanceTime(Begin, elapsed());
}

void SVGSMILElement::endedActiveInterval()
{
    clearTimesWithDynamicOrigins(m_beginTimes);
    clearTimesWithDynamicOrigins(m_endTimes);
}

void SVGSMILElement::dispatchPendingEvent(SMILEventSender* eventSender, const AtomString& eventType)
{
    ASSERT_UNUSED(eventSender, eventSender == &smilEventSenderSingleton());
    if (eventType == eventNames().repeatEventEvent && !m_pendingRepeatIterations.isEmpty())
        m_lastDispatchedRepeatIteration = m_pendingRepeatIterations.takeFirst();

    dispatchEvent(Event::create(eventType, Event::CanBubble::No, Event::IsCancelable::No));
}

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::ConditionEventListener)
    NODELETE static bool isType(const WebCore::EventListener& listener)
    {
        return listener.type() == WebCore::EventListener::ConditionEventListenerType;
    }
SPECIALIZE_TYPE_TRAITS_END()
