/*
 * Copyright (C) 2016-2020 Apple Inc. All rights reserved.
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

// FIXME: Remove the `__has_feature(modules)` condition when possible.
#if !__has_feature(modules)

#include <wtf/Compiler.h>
#include <wtf/Platform.h>

DECLARE_SYSTEM_HEADER

#if HAVE(PASSKIT_RECURRING_SUMMARY_ITEM)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKRecurringPaymentSummaryItem.h>
#else
#import <PassKit/PKRecurringPaymentSummaryItem.h>
#endif
#endif

#if HAVE(PASSKIT_RECURRING_PAYMENTS)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKRecurringPaymentRequest.h>
#else
#import <PassKit/PKRecurringPaymentRequest.h>
#endif
#endif

#if HAVE(PASSKIT_DEFERRED_SUMMARY_ITEM)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKDeferredPaymentSummaryItem.h>
#else
#import <PassKit/PKDeferredPaymentSummaryItem.h>
#endif
#endif

#if HAVE(PASSKIT_DEFERRED_PAYMENTS)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKDeferredPaymentRequest.h>
#else
#import <PassKit/PKDeferredPaymentRequest.h>
#endif
#endif

#if HAVE(PASSKIT_DISBURSEMENTS)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKDisbursementPaymentRequest.h>
#import <PassKitCore/PKDisbursementSummaryItem.h>
#import <PassKitCore/PKInstantFundsOutFeeSummaryItem.h>
#import <PassKitCore/PKDisbursementRequest.h>
#else
#import <PassKit/PKDisbursementSummaryItem.h>
#import <PassKit/PKInstantFundsOutFeeSummaryItem.h>
#endif
#endif

#if HAVE(PASSKIT_AUTOMATIC_RELOAD_SUMMARY_ITEM)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKAutomaticReloadPaymentSummaryItem.h>
#else
#import <PassKit/PKAutomaticReloadPaymentSummaryItem.h>
#endif
#endif

#if HAVE(PASSKIT_AUTOMATIC_RELOAD_PAYMENTS)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKAutomaticReloadPaymentRequest.h>
#else
#import <PassKit/PKAutomaticReloadPaymentRequest.h>
#endif
#endif

#if HAVE(PASSKIT_MULTI_MERCHANT_PAYMENTS)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKPaymentTokenContext.h>
#else
#import <PassKit/PKPaymentTokenContext.h>
#endif
#endif

#if HAVE(PASSKIT_PAYMENT_ORDER_DETAILS)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKPaymentRequestStatus.h>
#else
#import <PassKit/PKPaymentRequestStatus.h>
#endif
#endif

#if HAVE(PASSKIT_PAYMENT_REFERENCE_SESSION)
#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKPaymentReferenceSession.h>
#else
#import <PassKit/PKPaymentReferenceSession.h>
#endif
#endif

#if HAVE(PASSKIT_DELEGATED_WEB_CHECKOUT)
// FIXME: <rdar://193748128> (Remove delegated web checkout staging code from WebKit)
#if __has_include(<PassKitCore/PKPaymentDelegateSession.h>)
#import <PassKitCore/PKPaymentDelegateSession.h>
#import <PassKitCore/PKPaymentRequestStatus_Private.h>
#endif
#endif

#if !PLATFORM(MAC) || USE(APPLE_INTERNAL_SDK)

#if HAVE(PASSKIT_MODULARIZATION) && USE(APPLE_INTERNAL_SDK)
#import <PassKitCore/PKConstants.h>
#import <PassKitCore/PKError.h>
#else
#import <PassKit/PKConstants.h>
#import <PassKit/PKError.h>
#endif

#endif // !PLATFORM(MAC) || USE(APPLE_INTERNAL_SDK)

#if USE(APPLE_INTERNAL_SDK)

#if HAVE(PASSKIT_MODULARIZATION)
#import <PassKitCore/PKContact.h>
#import <PassKitCore/PKError_Private.h>
#import <PassKitCore/PKPassLibrary.h>
#import <PassKitCore/PKPayment.h>
#import <PassKitCore/PKPaymentMerchantSession_Private.h>
#import <PassKitCore/PKPaymentMethod.h>
#import <PassKitCore/PKPaymentPass.h>
#import <PassKitCore/PKPaymentSetupConfiguration_WebKit.h>
#import <PassKitCore/PKPaymentSetupRequest.h>
#else
#import <PassKit/PKContact.h>
#import <PassKit/PKError_Private.h>
#import <PassKit/PKPassLibrary.h>
#import <PassKit/PKPayment.h>
#import <PassKit/PKPaymentMethod.h>
#import <PassKit/PKPaymentPass.h>
#import <PassKit/PKPaymentSetupConfiguration_WebKit.h>
#import <PassKit/PKPaymentSetupRequest.h>
#endif

#import <PassKitCore/PKPaymentRequest_WebKit.h>

#if !HAVE(PASSKIT_INSTALLMENTS)
#if HAVE(PASSKIT_MODULARIZATION)
#import <PassKitCore/PKPaymentRequest_Private.h>
#else
#import <PassKit/PKPaymentRequest_Private.h>
#endif
#endif

#if HAVE(PASSKIT_DEFAULT_SHIPPING_METHOD)
#import <PassKitCore/PKShippingMethods.h>
#endif

#if HAVE(PASSKIT_SHIPPING_METHOD_DATE_COMPONENTS_RANGE)
#import <PassKitCore/PKDateComponentsRange.h>
#endif

#if HAVE(PASSKIT_MODULARIZATION)
#if PLATFORM(MAC)
#import <PassKitMacHelper/PKPaymentSetupController.h>
#else
#import <PassKitUI/PKPaymentSetupController.h>
#endif
#if PLATFORM(MAC)
#if HAVE(PASSKIT_MAC_HELPER_TEMP)
#import <PassKitMacHelperTemp/PKPaymentAuthorizationViewController_Private.h>
#else
#import <PassKitMacHelper/PKPaymentAuthorizationViewController_Private.h>
#endif
#endif
#if PLATFORM(IOS_FAMILY)
#import <PassKitUI/PKPaymentAuthorizationController_Private.h>
#import <PassKitUI/PKPaymentAuthorizationViewController_Private.h>
#import <PassKitUI/PKPaymentSetupViewController.h>
#endif
#else // HAVE(PASSKIT_MODULARIZATION)
#import <PassKit/PKPaymentSetupController.h>
#import <PassKit/PKPaymentAuthorizationViewController_Private.h>
#if PLATFORM(IOS_FAMILY)
#import <PassKit/PKPaymentAuthorizationController_Private.h>
#import <PassKit/PKPaymentSetupViewController.h>
#endif
#endif // HAVE(PASSKIT_MODULARIZATION)

#else // USE(APPLE_INTERNAL_SDK)

#import <Foundation/Foundation.h>
#import <PassKit/PassKit.h>

typedef NS_ENUM(NSUInteger, PKPaymentRequestAPIType) {
    PKPaymentRequestAPITypeInApp = 0,
    PKPaymentRequestAPITypeWebJS,
    PKPaymentRequestAPITypeWebPaymentRequest,
};

@class PKPayment;
@class PKPaymentToken;
@class PKShippingMethod;
@class PKDateComponentsRange;
@class PKPaymentMethod;

#if PLATFORM(IOS_FAMILY)

@protocol PKPaymentAuthorizationControllerPrivateDelegate;

NS_ASSUME_NONNULL_BEGIN

@interface PKPaymentAuthorizationController ()
+ (void)paymentServicesMerchantURLForAPIType:(PKPaymentRequestAPIType)APIType completion:(void(^)(NSURL *merchantURL, NSError *error))completion;
#if HAVE(PASSKIT_PAYMENT_SERVICES_MERCHANT_URL_IS_DELEGATED)
+ (void)paymentServicesMerchantURLForAPIType:(PKPaymentRequestAPIType)APIType isDelegated:(BOOL)isDelegated completion:(void(^)(NSURL *merchantURL, NSError *error))completion;
#endif
@property (nonatomic, assign, nullable) id<PKPaymentAuthorizationControllerPrivateDelegate> privateDelegate;
@end

@class PKPaymentMerchantSession;

@protocol PKPaymentAuthorizationControllerPrivateDelegate <NSObject>
@optional
- (void)paymentAuthorizationController:(PKPaymentAuthorizationController *)controller willFinishWithError:(NSError *)error;
- (void)paymentAuthorizationController:(PKPaymentAuthorizationController *)controller didRequestMerchantSession:(void(^)(PKPaymentMerchantSession *, NSError *))sessionBlock;
@end

@class PKPaymentSetupRequest;

@interface PKPaymentSetupViewController : UIViewController
- (instancetype)initWithPaymentSetupRequest:(PKPaymentSetupRequest *)paymentSetupRequest;
@end

NS_ASSUME_NONNULL_END

#elif PLATFORM(MAC)

#import <AppKit/AppKit.h>
#import <Contacts/Contacts.h>

NS_ASSUME_NONNULL_BEGIN

@interface PKPaymentAuthorizationViewController ()
+ (void)requestViewControllerWithPaymentRequest:(PKPaymentRequest *)paymentRequest completion:(void(^)(PKPaymentAuthorizationViewController *viewController, NSError *error))completion;
@end

NS_ASSUME_NONNULL_END

#endif // PLATFORM(MAC)

NS_ASSUME_NONNULL_BEGIN

@protocol PKPaymentAuthorizationViewControllerPrivateDelegate;

@class PKPaymentSetupConfiguration;
@class PKPaymentSetupFeature;
@class PKPaymentSetupRequest;

typedef NS_ENUM(NSInteger, PKPaymentSetupFeatureState) {
    PKPaymentSetupFeatureStateUnsupported,
    PKPaymentSetupFeatureStateSupported,
    PKPaymentSetupFeatureStateSupplementarySupported,
    PKPaymentSetupFeatureStateCompleted,
};

typedef NS_ENUM(NSInteger, PKPaymentSetupFeatureType) {
    PKPaymentSetupFeatureTypeApplePay,
    PKPaymentSetupFeatureTypeAppleCard,
};

typedef NS_OPTIONS(NSInteger, PKPaymentSetupFeatureSupportedOptions) {
    PKPaymentSetupFeatureSupportedOptionsInstallments = 1 << 0,
};

@interface PKPaymentSetupConfiguration : NSObject <NSSecureCoding>
@property (nonatomic, copy) NSString *referrerIdentifier;
@end

@interface PKPaymentSetupConfiguration ()
@property (nonatomic, strong) NSURL *originatingURL;
@property (nonatomic, copy) NSString *merchantIdentifier;
@property (nonatomic, copy) NSArray<NSString *> *signedFields;
@property (nonatomic, copy) NSString *signature;
@end

@interface PKPaymentSetupController : NSObject
+ (void)paymentSetupFeaturesForConfiguration:(PKPaymentSetupConfiguration *)paymentSetupConfiguration completion:(void(^)(NSArray <PKPaymentSetupFeature *> *paymentSetupFeatures))completion;
- (void)presentPaymentSetupRequest:(PKPaymentSetupRequest *)paymentSetupRequest completion:(void(^)(BOOL success))completion;
@end

@interface PKPaymentSetupFeature : NSObject <NSSecureCoding, NSCopying>
@property (nonatomic, assign, readonly) PKPaymentSetupFeatureType type;
@property (nonatomic, assign, readonly) PKPaymentSetupFeatureState state;
@property (nonatomic, assign, readonly) PKPaymentSetupFeatureSupportedOptions supportedOptions;
@end

@interface PKPaymentSetupRequest : NSObject <NSSecureCoding>
@property (nonatomic, strong) PKPaymentSetupConfiguration *configuration;
@property (nonatomic, strong) NSArray <PKPaymentSetupFeature *> *paymentSetupFeatures;
@end

@interface PKPaymentAuthorizationViewController ()
+ (void)paymentServicesMerchantURL:(void(^)(NSURL *merchantURL, NSError *error))completion;
+ (void)paymentServicesMerchantURLForAPIType:(PKPaymentRequestAPIType)APIType completion:(void(^)(NSURL *merchantURL, NSError *error))completion;
#if HAVE(PASSKIT_PAYMENT_SERVICES_MERCHANT_URL_IS_DELEGATED)
+ (void)paymentServicesMerchantURLForAPIType:(PKPaymentRequestAPIType)APIType isDelegated:(BOOL)isDelegated completion:(void(^)(NSURL *merchantURL, NSError *error))completion;
#endif
@property (nonatomic, assign, nullable) id<PKPaymentAuthorizationViewControllerPrivateDelegate> privateDelegate;
@end

@protocol PKPaymentAuthorizationViewControllerPrivateDelegate <NSObject>
- (void)paymentAuthorizationViewController:(PKPaymentAuthorizationViewController *)controller willFinishWithError:(NSError *)error;

@optional
- (void)paymentAuthorizationViewController:(PKPaymentAuthorizationViewController *)controller didRequestMerchantSession:(void(^)(PKPaymentMerchantSession *, NSError *))sessionBlock;
@end

@interface PKPaymentRequest ()
@property (nonatomic, strong) NSArray *thumbnailURLs;
@property (nonatomic, retain) NSURL *originatingURL;
@property (nonatomic, assign) BOOL expectsMerchantSession;
@property (nonatomic, strong) NSString *sourceApplicationBundleIdentifier;
@property (nonatomic, strong) NSString *sourceApplicationSecondaryIdentifier;
@property (nonatomic, strong) NSString *CTDataConnectionServiceType;
@property (nonatomic, copy) NSString *boundInterfaceIdentifier;
@end

#if !HAVE(PASSKIT_INSTALLMENTS)
@interface PKPaymentRequest ()
@property (nonatomic, assign) PKPaymentRequestAPIType APIType;
@end
#endif

#if HAVE(PKPAYMENTREQUEST_USERAGENT)
@interface PKPaymentRequest ()
@property (nonatomic, copy) NSString *userAgent;
@end
#endif

NS_ASSUME_NONNULL_END

#endif // USE(APPLE_INTERNAL_SDK)

NS_ASSUME_NONNULL_BEGIN

@interface PKPaymentMethod ()
@property (nonatomic, copy, readwrite) NSString *displayName;
@property (nonatomic, copy, readwrite) NSString *network;
@property (nonatomic, assign, readwrite) PKPaymentMethodType type;
@property (nonatomic, copy, readwrite) CNContact *billingAddress;
@end

@interface PKPaymentToken () <NSSecureCoding>
@property (nonatomic, strong, readwrite) PKPaymentMethod *paymentMethod;
@property (nonatomic, copy, readwrite) NSString *transactionIdentifier;
@property (nonatomic, copy, readwrite) NSData *paymentData;
@property (nonatomic, strong) NSURL *redeemURL;
@property (nonatomic, copy) NSString *retryNonce;
@end

@interface PKPayment () <NSSecureCoding>
@property (nonatomic, strong, readwrite) PKContact *billingContact;
@property (nonatomic, strong, readwrite) PKContact *shippingContact;
@property (nonatomic, strong, readwrite) PKPaymentToken *token;
@property (nonatomic, strong, readwrite) PKShippingMethod *shippingMethod;
@end

@interface PKShippingMethod () <NSSecureCoding>
@end

@interface PKPaymentMerchantSession () <NSSecureCoding>
@end

#if HAVE(PASSKIT_DEFAULT_SHIPPING_METHOD) && !USE(APPLE_INTERNAL_SDK)
@interface PKShippingMethods : NSObject
- (instancetype)initWithMethods:(NSArray<PKShippingMethod *> *)methods defaultMethod:(nullable PKShippingMethod *)defaultMethod;
@end

@interface PKPaymentRequest ()
@property (nonatomic, copy) PKShippingMethods *availableShippingMethods;
@end

@interface PKPaymentRequestUpdate ()
@property (nonatomic, copy) PKShippingMethods *availableShippingMethods;
@end
#endif // HAVE(PASSKIT_DEFAULT_SHIPPING_METHOD) && !USE(APPLE_INTERNAL_SDK)

NS_ASSUME_NONNULL_END

// FIXME: (rdar://165525506) This file is invalid in a module because PassKit has symbols with incorrect linkage.

extern "C"
void PKDrawApplePayButtonWithCornerRadius(_Nonnull CGContextRef, CGRect drawRect, CGFloat scale, CGFloat cornerRadius, PKPaymentButtonType, PKPaymentButtonStyle, NSString * _Nullable languageCode);

NS_ASSUME_NONNULL_BEGIN

@interface PKContact () <NSSecureCoding>
@end

@interface PKPassLibrary ()
- (void)openPaymentSetupForMerchantIdentifier:(NSString *)identifier domain:(NSString *)domain completion:(void(^)(BOOL success))completion;
@end

typedef void(^PKCanMakePaymentsCompletion)(BOOL isValid, NSError *);

#if HAVE(PASSKIT_ISSUING_REGION_CODE)
// FIXME: <rdar://188823158> (Remove PKPaymentMethod issuingRegionCode staging code from WebKit)
@interface PKPaymentMethod (IssuingRegionCode)
@property (nonatomic, copy, readonly, nullable) NSString *issuingRegionCode;
@end
#endif

#if HAVE(PASSKIT_DELEGATED_WEB_CHECKOUT)
// FIXME: <rdar://193748128> (Remove delegated web checkout staging code from WebKit)
#if !__has_include(<PassKitCore/PKPaymentDelegateSession.h>)
@interface PKPaymentDelegateSession : NSObject
@end

@interface PKPaymentRequestDelegateSessionUpdate : NSObject
- (instancetype)initWithStatus:(PKPaymentAuthorizationStatus)status delegateSession:(nullable PKPaymentDelegateSession *)session;
@property (nonatomic, assign) PKPaymentAuthorizationStatus status;
@property (nullable, nonatomic, strong) PKPaymentDelegateSession *session;
@end
#endif

@interface PKPaymentDelegateSession (DelegatedWebCheckout)
- (instancetype)initWithSessionData:(NSString *)sessionData;
@end

@interface PKPaymentRequest (DelegatedWebCheckout)
@property (nonatomic, assign) BOOL usesDelegateSession;
@end

#if PLATFORM(IOS_FAMILY)
@interface PKPaymentAuthorizationController (DelegatedWebCheckout)
+ (instancetype)delegatedWebCheckoutControllerWithOriginatingURL:(NSURL *)originatingURL thumbnailURLs:(NSArray<NSURL *> *)thumbnailURLs;
@end
#endif

#if PLATFORM(MAC)
@interface PKPaymentAuthorizationViewController (DelegatedWebCheckout)
+ (instancetype)delegatedWebCheckoutViewControllerWithOriginatingURL:(NSURL *)originatingURL thumbnailURLs:(NSArray<NSURL *> *)thumbnailURLs;
- (void)prepareForDelegatedWebCheckoutPresentationWithCompletion:(void (^)(BOOL ready))completion;
@end
#endif
#endif // HAVE(PASSKIT_DELEGATED_WEB_CHECKOUT)

#if ENABLE(APPLE_PAY_REFERENCE_SESSION)
// FIXME: <rdar://194653614> (Remove PKPaymentRequest referenceMerchantSessionData staging code from WebKit)
@interface PKPaymentRequest (ReferenceMerchantSessionData)
@property (nonatomic, copy, nullable) NSString *referenceMerchantSessionData;
@end
#endif

NS_ASSUME_NONNULL_END

#define PAL_PASSKIT_SPI_GUARD_AGAINST_INDIRECT_INCLUSION
#import "PassKitInstallmentsSPI.h"
#undef PAL_PASSKIT_SPI_GUARD_AGAINST_INDIRECT_INCLUSION

#endif // !__has_feature(modules)
