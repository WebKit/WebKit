/*
 * Copyright (C) 2010-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "AXObjectCache.h"
#import "CocoaAccessibilityConstants.h"

#if PLATFORM(IOS_FAMILY)

#import "AXNotifications.h"
#import "AccessibilityObject.h"
#import "Chrome.h"
#import "ChromeClient.h"
#import "DocumentPage.h"
#import "DocumentView.h"
#import "RenderObject.h"
#import "RenderObjectDocument.h"
#import "WebAccessibilityObjectWrapperIOS.h"
#import <wtf/RetainPtr.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/MakeString.h>

namespace WebCore {

void AXObjectCache::initializeUserDefaultValues()
{
}

void AXObjectCache::attachWrapper(AccessibilityObject& object)
{
    RetainPtr<AccessibilityObjectWrapper> wrapper = adoptNS([[WebAccessibilityObjectWrapper alloc] initWithAccessibilityObject:object]);
    object.setWrapper(wrapper.get());
}

ASCIILiteral AXObjectCache::notificationPlatformName(AXNotification notification)
{
    ASCIILiteral name;

    switch (notification) {
    case AXNotification::ActiveDescendantChanged:
    case AXNotification::FocusedUIElementChanged:
        name = "AXFocusChanged"_s;
        break;
    case AXNotification::ImageOverlayChanged:
        name = "AXImageOverlayChanged"_s;
        break;
    case AXNotification::PageScrolled:
        name = "AXPageScrolled"_s;
        break;
    case AXNotification::SelectedCellsChanged:
        name = "AXSelectedCellsChanged"_s;
        break;
    case AXNotification::SelectedTextChanged:
        name = "AXSelectedTextChanged"_s;
        break;
    case AXNotification::LiveRegionChanged:
    case AXNotification::LiveRegionCreated:
        name = "AXLiveRegionChanged"_s;
        break;
    case AXNotification::InvalidStatusChanged:
        name = "AXInvalidStatusChanged"_s;
        break;
    case AXNotification::CheckedStateChanged:
    case AXNotification::ValueChanged:
        name = "AXValueChanged"_s;
        break;
    case AXNotification::ExpandedChanged:
        name = "AXExpandedChanged"_s;
        break;
    case AXNotification::CurrentStateChanged:
        name = "AXCurrentStateChanged"_s;
        break;
    case AXNotification::SortDirectionChanged:
        name = "AXSortDirectionChanged"_s;
        break;
    case AXNotification::AnnouncementRequested:
        name = "AXAnnouncementRequested"_s;
        break;
    case AXNotification::PossibleFormValidationError:
        name = "AXPossibleFormValidationError"_s;
        break;
    default:
        break;
    }

    return name;
}

void AXObjectCache::relayNotification(String&& notificationName, RetainPtr<NSData>&& notificationData)
{
    if (RefPtr page = document() ? document()->page() : nullptr)
        page->chrome().relayAccessibilityNotification(WTF::move(notificationName), WTF::move(notificationData));
}

static bool isNameChangeNotification(AXNotification notification)
{
    switch (notification) {
    case AXNotification::LabelChanged:
    case AXNotification::TextChanged:
    case AXNotification::TextUnderElementChanged:
        return true;
    default:
        return false;
    }
}

void AXObjectCache::announceFocusedElementNameChangeIfNeeded(AccessibilityObject& object)
{
    RefPtr focusedObject = focusedObjectForLocalFrame();
    if (!focusedObject || (focusedObject != &object && !object.isDescendantOfObject(*focusedObject)))
        return;

    String name = [protect(focusedObject->wrapper()) accessibilityLabel];
    if (m_focusedObjectIDForNameChanges != focusedObject->objectID()) {
        m_focusedObjectIDForNameChanges = focusedObject->objectID();
        m_focusedObjectName = WTF::move(name);
        return;
    }

    if (name.isEmpty() || name == m_focusedObjectName)
        return;

    m_focusedObjectName = name;
    postPlatformAnnouncementNotification(name);
}

void AXObjectCache::postPlatformNotification(AccessibilityObject& object, AXNotification notification)
{
    if (notification == AXNotification::FocusedUIElementChanged) {
        if (RefPtr focusedObject = focusedObjectForLocalFrame()) {
            m_focusedObjectIDForNameChanges = focusedObject->objectID();
            m_focusedObjectName = [protect(focusedObject->wrapper()) accessibilityLabel];
        }
    } else if (isNameChangeNotification(notification))
        announceFocusedElementNameChangeIfNeeded(object);

    auto stringNotification = notificationPlatformName(notification);
    if (stringNotification.isEmpty())
        return;

    auto notificationName = stringNotification.createNSString();
    // The wrapper must outlive the call chain: accessibilityOverrideProcessNotification: re-enters WebKit and can detach the AccessibilityObject, clearing m_wrapper mid-call.
    RetainPtr wrapper = object.wrapper();
    [wrapper accessibilityOverrideProcessNotification:notificationName.get() notificationData:nil];

    // To simulate AX notifications for LayoutTests on the simulator, call
    // the wrapper's accessibilityPostedNotification.
    [wrapper accessibilityPostedNotification:notificationName.get()];
}

void AXObjectCache::postPlatformAnnouncementNotification(const String& message)
{
    auto notificationName = notificationPlatformName(AXNotification::AnnouncementRequested).createNSString();
    RetainPtr nsMessage = message.createNSString();
    if (RefPtr root = m_document ? getOrCreate(protect(m_document.get()->view())) : nullptr) {
        RetainPtr wrapper = root->wrapper();
        [wrapper accessibilityOverrideProcessNotification:notificationName.get() notificationData:[nsMessage dataUsingEncoding:NSUTF8StringEncoding]];

        // To simulate AX notifications for LayoutTests on the simulator, call
        // the wrapper's accessibilityPostedNotification.
        [wrapper accessibilityPostedNotification:notificationName.get() userInfo:@{ notificationName.get() : nsMessage.get() }];
    }
}

void AXObjectCache::postPlatformARIANotifyNotification(AccessibilityObject&, const AriaNotifyData& notificationData)
{
    if (RefPtr page = document() ? document()->page() : nullptr)
        page->chrome().relayAriaNotifyNotification(AriaNotifyData { notificationData });

    // For tests, also call the wrapper's accessibilityPostedNotification.
    if (gShouldRepostNotificationsForTests) [[unlikely]] {
        if (RefPtr root = m_document ? getOrCreate(protect(m_document.get()->view())) : nullptr) {
            RetainPtr notificationName = notificationPlatformName(AXNotification::AnnouncementRequested).createNSString();
            RetainPtr message = notificationData.message.createNSString();
            RetainPtr announcementString = adoptNS([[NSAttributedString alloc] initWithString:message.get() attributes:@{
                @"UIAccessibilityARIAPriority": notifyPriorityToAXValueString(notificationData.priority).get(),
                @"UIAccessibilityARIAInterruptBehavior": interruptBehaviorToAXValueString(notificationData.interrupt).get(),
                @"UIAccessibilitySpeechAttributeLanguage": notificationData.language.createNSString().get()
            }]);
            [protect(root->wrapper()) accessibilityPostedNotification:notificationName.get() userInfo:@{ notificationName.get() : announcementString.get() }];
        }
    }
}

void AXObjectCache::postCaptionsDisplayedNotification(const Vector<String>& captions)
{
    // The UI process forwards the captions to MediaAccessibility, which notifies VoiceOver.
    if (RefPtr page = document() ? document()->page() : nullptr)
        page->chrome().client().didDisplayCaptions(Vector<String> { captions });

    // For tests, also call the wrapper's accessibilityPostedNotification.
    if (gShouldRepostNotificationsForTests) [[unlikely]] {
        if (RefPtr root = m_document ? getOrCreate(protect(m_document.get()->view())) : nullptr) {
            RetainPtr textRuns = createNSArray(captions);
            [protect(root->wrapper()) accessibilityPostedNotification:@"AXCaptionsDisplayed" userInfo:@{ @"AXCaptionsDisplayedTextRuns": textRuns.get() }];
        }
    }
}

void AXObjectCache::onValidationMessageShown(Element& element, const String& message)
{
    // The validation bubble is hidden from VoiceOver, so announce which field the message is about.
    RefPtr object = getOrCreate(element);
    String label = object ? object->computedLabel() : String();
    announce(label.isEmpty() ? message : makeString(label, ", "_s, message));
}

// These are re-defined here for testing purposes. They are not in a header to prevent colliding with the SDK constants.
static NSString * const UIAccessibilityPriorityLow = @"UIAccessibilityPriorityLow";
static NSString * const UIAccessibilityPriorityDefault = @"UIAccessibilityPriorityDefault";
static NSString * const UIAccessibilitySpeechAttributeAnnouncementPriority = @"UIAccessibilitySpeechAttributeAnnouncementPriority";
static NSString * const UIAccessibilityTokenLiveRegionAnnouncement = @"UIAccessibilityTokenLiveRegionAnnouncement";

void AXObjectCache::postPlatformLiveRegionNotification(AccessibilityObject&, const LiveRegionAnnouncementData& notificationData)
{
    if (RefPtr page = document() ? document()->page() : nullptr)
        page->chrome().relayLiveRegionNotification(LiveRegionAnnouncementData { notificationData });

    // For tests, also call the wrapper's accessibilityPostedNotification.
    if (gShouldRepostNotificationsForTests) [[unlikely]] {
        if (RefPtr root = m_document ? getOrCreate(protect(m_document.get()->view())) : nullptr) {
            RetainPtr notificationName = notificationPlatformName(AXNotification::AnnouncementRequested).createNSString();
            RetainPtr priority = notificationData.status == LiveRegionStatus::Assertive ? UIAccessibilityPriorityDefault : UIAccessibilityPriorityLow;

            auto mutableAttributedString = adoptNS([[NSMutableAttributedString alloc] initWithAttributedString:notificationData.message.nsAttributedString().get()]);
            [mutableAttributedString addAttribute:UIAccessibilitySpeechAttributeAnnouncementPriority value:priority.get() range:NSMakeRange(0, [mutableAttributedString length])];
            [mutableAttributedString addAttribute:UIAccessibilityTokenLiveRegionAnnouncement value:@(YES) range:NSMakeRange(0, [mutableAttributedString length])];

            [protect(root->wrapper()) accessibilityPostedNotification:notificationName.get() userInfo:@{ notificationName.get() : mutableAttributedString.get() }];
        }
    }
}

void AXObjectCache::postPlatformPossibleFormValidationErrorNotification(AccessibilityObject& object, const PossibleFormValidationErrorData& formData)
{
    RetainPtr notificationName = notificationPlatformName(AXNotification::PossibleFormValidationError).createNSString();
    RetainPtr unannouncedText = createNSArray(formData.unannouncedText, [] (const String& text) {
        return text.createNSString();
    });
    NSDictionary *userInfo = @{
        NSAccessibilityFormValidationUnannouncedTextKey: unannouncedText.get(),
        NSAccessibilityFormValidationErrorFieldCountKey: @(formData.errorFieldCount),
        NSAccessibilityFormValidationTargetIsSubmitterKey: @(formData.targetIsSubmitter),
    };

    NSError *error = nil;
    RetainPtr data = [NSKeyedArchiver archivedDataWithRootObject:userInfo requiringSecureCoding:YES error:&error];
    // Elements cannot be archived, so the accessibility bundle asks the wrapper for the fields while it relays the notification.
    RetainPtr<NSArray> fields;
    if (auto* container = formData.container.get()) {
        fields = createNSArray(formFieldObjects(*container), [](const Ref<AccessibilityObject>& field) -> id {
            return field->wrapper();
        });
    }

    // The wrapper must outlive the call chain. accessibilityOverrideProcessNotification re-enters WebKit and can
    // detach the AccessibilityObject, clearing m_wrapper mid-call.
    RetainPtr wrapper = object.wrapper();
    if (data) {
        [wrapper _setAccessibilityFormValidationFields:fields.get()];
        [wrapper accessibilityOverrideProcessNotification:notificationName.get() notificationData:data.get()];
        [wrapper _setAccessibilityFormValidationFields:nil];
    }

    // For tests, also call the wrapper's accessibilityPostedNotification.
    if (gShouldRepostNotificationsForTests) [[unlikely]] {
        RetainPtr testUserInfo = adoptNS([[NSMutableDictionary alloc] initWithDictionary:userInfo]);
        if (fields)
            [testUserInfo setObject:fields.get() forKey:NSAccessibilityFormValidationFieldsKey];
        [wrapper accessibilityPostedNotification:notificationName.get() userInfo:testUserInfo.get()];
    }
}

void AXObjectCache::postTextSelectionChangePlatformNotification(AccessibilityObject* object, const AXTextStateChangeIntent&, const VisibleSelection&)
{
    if (object)
        postPlatformNotification(*object, AXNotification::SelectedTextChanged);
}

void AXObjectCache::postTextStateChangePlatformNotification(AccessibilityObject* object, AXTextEditType, const String&, const VisiblePosition&)
{
    if (object)
        postPlatformNotification(*object, AXNotification::ValueChanged);
}

void AXObjectCache::postTextReplacementPlatformNotification(AccessibilityObject* object, AXTextEditType, const String&, AXTextEditType, const String&, const VisiblePosition&)
{
    if (object)
        postPlatformNotification(*object, AXNotification::ValueChanged);
}

void AXObjectCache::postTextReplacementPlatformNotificationForTextControl(AccessibilityObject* object, const String&, const String&)
{
    if (object)
        postPlatformNotification(*object, AXNotification::ValueChanged);
}

void AXObjectCache::frameLoadingEventPlatformNotification(RenderView* renderView, AXLoadingEvent loadingEvent)
{
    if (!renderView || loadingEvent != AXLoadingEvent::Finished) {
        // It's not always safe to call getOrCreate (e.g. if layout is dirty), so
        // only do so if necessary based on the loading event type.
        return;
    }

    if (renderView->document().isTopDocument()) {
        if (RefPtr axWebArea = getOrCreate(*renderView))
            postPlatformNotification(*axWebArea, AXNotification::LoadComplete);
    }
}

void AXObjectCache::platformHandleFocusedUIElementChanged(AccessibilityObject* oldFocus, AccessibilityObject* newFocus)
{
    RefPtr notificationTarget = newFocus;
    if (!notificationTarget)
        notificationTarget = oldFocus ? oldFocus : rootWebArea();

    postNotification(notificationTarget.get(), AXNotification::FocusedUIElementChanged);
}

void AXObjectCache::handleScrolledToAnchor(const Node&)
{
}

void AXObjectCache::platformPerformDeferredCacheUpdate()
{
}

} // namespace WebCore

#endif // PLATFORM(IOS_FAMILY)
