/*
 * Copyright (C) 2015-2019 Apple Inc. All rights reserved.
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

#pragma once

#if ENABLE(APPLE_PAY)

#include <WebCore/ApplePayAutomaticReloadPaymentRequest.h>
#include <WebCore/ApplePayDeferredPaymentRequest.h>
#include <WebCore/ApplePayDisbursementRequest.h>
#include <WebCore/ApplePayError.h>
#include <WebCore/ApplePayLaterAvailability.h>
#include <WebCore/ApplePayLineItem.h>
#include <WebCore/ApplePayPaymentTokenContext.h>
#include <WebCore/ApplePayRecurringPaymentRequest.h>
#include <WebCore/ApplePayShippingContactEditingMode.h>
#include <WebCore/ApplePayShippingMethod.h>
#include <WebCore/PaymentContact.h>
#include <WebCore/PaymentInstallmentConfigurationWebCore.h>
#include <wtf/RefPtr.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

enum class ApplePaySessionPaymentRequestShippingType : uint8_t {
    Shipping,
    Delivery,
    StorePickup,
    ServicePickup,
};

struct ApplePaySessionPaymentRequestContactFields {
    bool postalAddress { false };
    bool phone { false };
    bool email { false };
    bool name { false };
    bool phoneticName { false };
};

class ApplePaySessionPaymentRequest {
public:
    NODELETE WEBCORE_EXPORT ApplePaySessionPaymentRequest();
    WEBCORE_EXPORT ~ApplePaySessionPaymentRequest();

    unsigned version() const { return m_version; }
    void setVersion(unsigned version) { m_version = version; }

    const String& countryCode() const LIFETIME_BOUND { return m_countryCode; }
    void setCountryCode(const String& countryCode) { m_countryCode = countryCode; }

    const String& currencyCode() const LIFETIME_BOUND { return m_currencyCode; }
    void setCurrencyCode(const String& currencyCode) { m_currencyCode = currencyCode; }

    using ContactFields = ApplePaySessionPaymentRequestContactFields;

    const ContactFields& requiredBillingContactFields() const LIFETIME_BOUND { return m_requiredBillingContactFields; }
    void setRequiredBillingContactFields(const ContactFields& requiredBillingContactFields) { m_requiredBillingContactFields = requiredBillingContactFields; }

    const PaymentContact& billingContact() const LIFETIME_BOUND { return m_billingContact; }
    void setBillingContact(const PaymentContact& billingContact) { m_billingContact = billingContact; }

    const ContactFields& requiredShippingContactFields() const LIFETIME_BOUND { return m_requiredShippingContactFields; }
    void setRequiredShippingContactFields(const ContactFields& requiredShippingContactFields) { m_requiredShippingContactFields = requiredShippingContactFields; }

    const PaymentContact& shippingContact() const LIFETIME_BOUND { return m_shippingContact; }
    void setShippingContact(const PaymentContact& shippingContact) { m_shippingContact = shippingContact; }

    const Vector<String>& supportedNetworks() const LIFETIME_BOUND { return m_supportedNetworks; }
    void setSupportedNetworks(Vector<String>&& supportedNetworks) { m_supportedNetworks = WTF::move(supportedNetworks); }

    struct MerchantCapabilities {
        bool supports3DS { false };
        bool supportsEMV { false };
        bool supportsCredit { false };
        bool supportsDebit { false };
#if ENABLE(APPLE_PAY_DISBURSEMENTS)
        bool supportsInstantFundsOut { false };
#endif
    };

    const MerchantCapabilities& merchantCapabilities() const LIFETIME_BOUND { return m_merchantCapabilities; }
    void setMerchantCapabilities(const MerchantCapabilities& merchantCapabilities) { m_merchantCapabilities = merchantCapabilities; }

    using ShippingType = ApplePaySessionPaymentRequestShippingType;
    ShippingType shippingType() const { return m_shippingType; }
    void setShippingType(ShippingType shippingType) { m_shippingType = shippingType; }

    const Vector<ApplePayShippingMethod>& shippingMethods() const LIFETIME_BOUND { return m_shippingMethods; }
    void setShippingMethods(const Vector<ApplePayShippingMethod>& shippingMethods) { m_shippingMethods = shippingMethods; }

    const Vector<ApplePayLineItem>& lineItems() const LIFETIME_BOUND { return m_lineItems; }
    void setLineItems(const Vector<ApplePayLineItem>& lineItems) { m_lineItems = lineItems; }

    const ApplePayLineItem& total() const LIFETIME_BOUND { return m_total; };
    void setTotal(const ApplePayLineItem& total) { m_total = total; }

    const String& applicationData() const LIFETIME_BOUND { return m_applicationData; }
    void setApplicationData(const String& applicationData) { m_applicationData = applicationData; }

    const Vector<String>& supportedCountries() const LIFETIME_BOUND { return m_supportedCountries; }
    void setSupportedCountries(Vector<String>&& supportedCountries) { m_supportedCountries = WTF::move(supportedCountries); }

    enum class Requester : bool {
        ApplePayJS,
        PaymentRequest,
    };

    Requester requester() const { return m_requester; }
    void setRequester(Requester requester) { m_requester = requester; }

#if HAVE(PASSKIT_INSTALLMENTS)
    const PaymentInstallmentConfiguration& installmentConfiguration() const LIFETIME_BOUND { return m_installmentConfiguration; }
    void setInstallmentConfiguration(PaymentInstallmentConfiguration&& installmentConfiguration) { m_installmentConfiguration = WTF::move(installmentConfiguration); }
#endif

#if ENABLE(APPLE_PAY_COUPON_CODE)
    std::optional<bool> supportsCouponCode() const { return m_supportsCouponCode; }
    void setSupportsCouponCode(std::optional<bool> supportsCouponCode) { m_supportsCouponCode = supportsCouponCode; }

    const String& couponCode() const LIFETIME_BOUND { return m_couponCode; }
    void setCouponCode(const String& couponCode) { m_couponCode = couponCode; }
#endif

#if ENABLE(APPLE_PAY_SHIPPING_CONTACT_EDITING_MODE)
    const std::optional<ApplePayShippingContactEditingMode>& shippingContactEditingMode() const LIFETIME_BOUND { return m_shippingContactEditingMode; }
    void setShippingContactEditingMode(const std::optional<ApplePayShippingContactEditingMode>& shippingContactEditingMode) { m_shippingContactEditingMode = shippingContactEditingMode; }
#endif

#if ENABLE(APPLE_PAY_RECURRING_PAYMENTS)
    const std::optional<ApplePayRecurringPaymentRequest>& recurringPaymentRequest() const LIFETIME_BOUND { return m_recurringPaymentRequest; }
    void setRecurringPaymentRequest(std::optional<ApplePayRecurringPaymentRequest>&& recurringPaymentRequest) { m_recurringPaymentRequest = WTF::move(recurringPaymentRequest); }
#endif

#if ENABLE(APPLE_PAY_AUTOMATIC_RELOAD_PAYMENTS)
    const std::optional<ApplePayAutomaticReloadPaymentRequest>& automaticReloadPaymentRequest() const LIFETIME_BOUND { return m_automaticReloadPaymentRequest; }
    void setAutomaticReloadPaymentRequest(std::optional<ApplePayAutomaticReloadPaymentRequest>&& automaticReloadPaymentRequest) { m_automaticReloadPaymentRequest = WTF::move(automaticReloadPaymentRequest); }
#endif

#if ENABLE(APPLE_PAY_MULTI_MERCHANT_PAYMENTS)
    const std::optional<Vector<ApplePayPaymentTokenContext>>& multiTokenContexts() const LIFETIME_BOUND { return m_multiTokenContexts; }
    void setMultiTokenContexts(std::optional<Vector<ApplePayPaymentTokenContext>>&& multiTokenContexts) { m_multiTokenContexts = WTF::move(multiTokenContexts); }
#endif

#if ENABLE(APPLE_PAY_DEFERRED_PAYMENTS)
    const std::optional<ApplePayDeferredPaymentRequest>& deferredPaymentRequest() const LIFETIME_BOUND { return m_deferredPaymentRequest; }
    void setDeferredPaymentRequest(std::optional<ApplePayDeferredPaymentRequest>&& deferredPaymentRequest) { m_deferredPaymentRequest = WTF::move(deferredPaymentRequest); }
#endif

#if ENABLE(APPLE_PAY_DISBURSEMENTS)
    const std::optional<ApplePayDisbursementRequest>& disbursementRequest() const LIFETIME_BOUND { return m_disbursementRequest; }
    void setDisbursementRequest(std::optional<ApplePayDisbursementRequest>&& disbursementRequest) { m_disbursementRequest = WTF::move(disbursementRequest); }
#endif

#if ENABLE(APPLE_PAY_LATER_AVAILABILITY)
    const std::optional<ApplePayLaterAvailability>& applePayLaterAvailability() const LIFETIME_BOUND { return m_applePayLaterAvailability; }
    void setApplePayLaterAvailability(const std::optional<ApplePayLaterAvailability>& applePayLaterAvailability) { m_applePayLaterAvailability = applePayLaterAvailability; }
#endif

#if ENABLE(APPLE_PAY_MERCHANT_CATEGORY_CODE)
    const String& merchantCategoryCode() const LIFETIME_BOUND { return m_merchantCategoryCode; }
    void setMerchantCategoryCode(const String& merchantCategoryCode) { m_merchantCategoryCode = merchantCategoryCode; }
#endif

#if ENABLE(APPLE_PAY_DELEGATED_REQUEST)
    std::optional<bool> isDelegatedRequest() const { return m_isDelegatedRequest; }
    void setIsDelegatedRequest(const std::optional<bool> isDelegatedRequest) { m_isDelegatedRequest = isDelegatedRequest; }
#endif

#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
    bool usesDelegateValidation() const { return m_usesDelegateValidation; }
    void setUsesDelegateValidation(bool usesDelegateValidation) { m_usesDelegateValidation = usesDelegateValidation; }
#endif

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
    const String& referenceMerchantSession() const LIFETIME_BOUND { return m_referenceMerchantSession; }
    void setReferenceMerchantSession(String&& referenceMerchantSession) { m_referenceMerchantSession = WTF::move(referenceMerchantSession); }
#endif

    ApplePaySessionPaymentRequest(String&& countryCode
        , String&& currencyCode
        , ContactFields&& requiredBillingContactFields
        , PaymentContact&& billingContact
        , ContactFields&& requiredShippingContactFields
        , PaymentContact&& shippingContact
        , Vector<String>&& supportedNetworks
        , MerchantCapabilities&& merchantCapabilities
        , ApplePaySessionPaymentRequestShippingType&& shippingType
        , Vector<ApplePayShippingMethod>&& shippingMethods
        , Vector<ApplePayLineItem>&& lineItems
        , ApplePayLineItem&& total
        , String applicationData
        , Vector<String>&& supportedCountries
        , Requester&& requester
#if HAVE(PASSKIT_INSTALLMENTS)
        , PaymentInstallmentConfiguration&& installmentConfiguration
#endif
#if ENABLE(APPLE_PAY_SHIPPING_CONTACT_EDITING_MODE)
        , std::optional<ApplePayShippingContactEditingMode>&& shippingContactEditingMode
#endif
#if ENABLE(APPLE_PAY_COUPON_CODE)
        , std::optional<bool> supportsCouponCode
        , String couponCode
#endif
#if ENABLE(APPLE_PAY_RECURRING_PAYMENTS)
        , std::optional<ApplePayRecurringPaymentRequest>&& recurringPaymentRequest
#endif
#if ENABLE(APPLE_PAY_AUTOMATIC_RELOAD_PAYMENTS)
        , std::optional<ApplePayAutomaticReloadPaymentRequest>&& automaticReloadPaymentRequest
#endif
#if ENABLE(APPLE_PAY_MULTI_MERCHANT_PAYMENTS)
        , std::optional<Vector<ApplePayPaymentTokenContext>>&& multiTokenContexts
#endif
#if ENABLE(APPLE_PAY_DEFERRED_PAYMENTS)
        , std::optional<ApplePayDeferredPaymentRequest>&& deferredPaymentRequest
#endif
#if ENABLE(APPLE_PAY_DISBURSEMENTS)
        , std::optional<ApplePayDisbursementRequest>&& disbursementRequest
#endif
#if ENABLE(APPLE_PAY_LATER_AVAILABILITY)
        , std::optional<ApplePayLaterAvailability>&& applePayLaterAvailability
#endif
#if ENABLE(APPLE_PAY_MERCHANT_CATEGORY_CODE)
        , String&& merchantCategoryCode
#endif
#if ENABLE(APPLE_PAY_DELEGATED_REQUEST)
        , std::optional<bool> isDelegatedRequest
#endif
#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
        , bool usesDelegateValidation
#endif
#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
        , String&& referenceMerchantSession
#endif
        )
            : m_countryCode(WTF::move(countryCode))
            , m_currencyCode(WTF::move(currencyCode))
            , m_requiredBillingContactFields(WTF::move(requiredBillingContactFields))
            , m_billingContact(WTF::move(billingContact))
            , m_requiredShippingContactFields(WTF::move(requiredShippingContactFields))
            , m_shippingContact(WTF::move(shippingContact))
            , m_supportedNetworks(WTF::move(supportedNetworks))
            , m_merchantCapabilities(WTF::move(merchantCapabilities))
            , m_shippingType(WTF::move(shippingType))
            , m_shippingMethods(WTF::move(shippingMethods))
            , m_lineItems(WTF::move(lineItems))
            , m_total(WTF::move(total))
            , m_applicationData(WTF::move(applicationData))
            , m_supportedCountries(WTF::move(supportedCountries))
            , m_requester(WTF::move(requester))
#if HAVE(PASSKIT_INSTALLMENTS)
            , m_installmentConfiguration(WTF::move(installmentConfiguration))
#endif
#if ENABLE(APPLE_PAY_SHIPPING_CONTACT_EDITING_MODE)
            , m_shippingContactEditingMode(WTF::move(shippingContactEditingMode))
#endif
#if ENABLE(APPLE_PAY_COUPON_CODE)
            , m_supportsCouponCode(WTF::move(supportsCouponCode))
            , m_couponCode(WTF::move(couponCode))
#endif
#if ENABLE(APPLE_PAY_RECURRING_PAYMENTS)
            , m_recurringPaymentRequest(WTF::move(recurringPaymentRequest))
#endif
#if ENABLE(APPLE_PAY_AUTOMATIC_RELOAD_PAYMENTS)
            , m_automaticReloadPaymentRequest(WTF::move(automaticReloadPaymentRequest))
#endif
#if ENABLE(APPLE_PAY_MULTI_MERCHANT_PAYMENTS)
            , m_multiTokenContexts(WTF::move(multiTokenContexts))
#endif
#if ENABLE(APPLE_PAY_DEFERRED_PAYMENTS)
            , m_deferredPaymentRequest(WTF::move(deferredPaymentRequest))
#endif
#if ENABLE(APPLE_PAY_DISBURSEMENTS)
            , m_disbursementRequest(WTF::move(disbursementRequest))
#endif
#if ENABLE(APPLE_PAY_LATER_AVAILABILITY)
            , m_applePayLaterAvailability(WTF::move(applePayLaterAvailability))
#endif
#if ENABLE(APPLE_PAY_MERCHANT_CATEGORY_CODE)
            , m_merchantCategoryCode(WTF::move(merchantCategoryCode))
#endif
#if ENABLE(APPLE_PAY_DELEGATED_REQUEST)
            , m_isDelegatedRequest(isDelegatedRequest)
#endif
#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
            , m_usesDelegateValidation(usesDelegateValidation)
#endif
#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
            , m_referenceMerchantSession(WTF::move(referenceMerchantSession))
#endif
            { }

private:
    unsigned m_version { 0 };

    String m_countryCode;
    String m_currencyCode;

    ContactFields m_requiredBillingContactFields;
    PaymentContact m_billingContact;

    ContactFields m_requiredShippingContactFields;
    PaymentContact m_shippingContact;

    Vector<String> m_supportedNetworks;
    MerchantCapabilities m_merchantCapabilities;

    ShippingType m_shippingType { ShippingType::Shipping };
    Vector<ApplePayShippingMethod> m_shippingMethods;

    Vector<ApplePayLineItem> m_lineItems;
    ApplePayLineItem m_total;

    String m_applicationData;
    Vector<String> m_supportedCountries;

    Requester m_requester { Requester::ApplePayJS };

#if HAVE(PASSKIT_INSTALLMENTS)
    PaymentInstallmentConfiguration m_installmentConfiguration;
#endif

#if ENABLE(APPLE_PAY_SHIPPING_CONTACT_EDITING_MODE)
    std::optional<ApplePayShippingContactEditingMode> m_shippingContactEditingMode;
#endif

#if ENABLE(APPLE_PAY_COUPON_CODE)
    std::optional<bool> m_supportsCouponCode;
    String m_couponCode;
#endif

#if ENABLE(APPLE_PAY_RECURRING_PAYMENTS)
    std::optional<ApplePayRecurringPaymentRequest> m_recurringPaymentRequest;
#endif

#if ENABLE(APPLE_PAY_AUTOMATIC_RELOAD_PAYMENTS)
    std::optional<ApplePayAutomaticReloadPaymentRequest> m_automaticReloadPaymentRequest;
#endif

#if ENABLE(APPLE_PAY_MULTI_MERCHANT_PAYMENTS)
    std::optional<Vector<ApplePayPaymentTokenContext>> m_multiTokenContexts;
#endif

#if ENABLE(APPLE_PAY_DEFERRED_PAYMENTS)
    std::optional<ApplePayDeferredPaymentRequest> m_deferredPaymentRequest;
#endif

#if ENABLE(APPLE_PAY_DISBURSEMENTS)
    std::optional<ApplePayDisbursementRequest> m_disbursementRequest;
#endif

#if ENABLE(APPLE_PAY_LATER_AVAILABILITY)
    std::optional<ApplePayLaterAvailability> m_applePayLaterAvailability;
#endif

#if ENABLE(APPLE_PAY_MERCHANT_CATEGORY_CODE)
    String m_merchantCategoryCode;
#endif

#if ENABLE(APPLE_PAY_DELEGATED_REQUEST)
    std::optional<bool> m_isDelegatedRequest;
#endif

#if ENABLE(APPLE_PAY_DELEGATED_WEB_CHECKOUT)
    bool m_usesDelegateValidation { false };
#endif

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
    String m_referenceMerchantSession;
#endif
};

} // namespace WebCore

#endif
