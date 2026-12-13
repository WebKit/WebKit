/*
 * Copyright (C) 2010-2020 Apple Inc. All rights reserved.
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

#import "config.h"
#import "InjectedBundle.h"

#import "APIArray.h"
#import "APIData.h"
#import "Logging.h"
#import "WKBrowsingContextHandle.h"
#import "WKBundleAPICast.h"
#import "WKBundleInitialize.h"
#import "WKWebProcessBundleParameters.h"
#import "WKWebProcessPlugInInternal.h"
#import "WebProcessCreationParameters.h"
#import <CoreFoundation/CFURL.h>
#import <Foundation/NSBundle.h>
#import <WebCore/PlatformKeyboardEvent.h>
#import <dlfcn.h>
#import <objc/runtime.h>
#import <stdio.h>
#import <wtf/RetainPtr.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/darwin/DarwinExtras.h>
#import <wtf/text/CString.h>
#import <wtf/text/WTFString.h>

namespace WebKit {
using namespace WebCore;

#if PLATFORM(MAC)
static NSEventModifierFlags currentModifierFlags(id self, SEL _cmd)
{
    auto currentModifiers = PlatformKeyboardEvent::currentStateOfModifierKeys();
    NSEventModifierFlags modifiers = 0;

    if (currentModifiers.contains(PlatformEvent::Modifier::ShiftKey))
        modifiers |= NSEventModifierFlagShift;
    if (currentModifiers.contains(PlatformEvent::Modifier::ControlKey))
        modifiers |= NSEventModifierFlagControl;
    if (currentModifiers.contains(PlatformEvent::Modifier::AltKey))
        modifiers |= NSEventModifierFlagOption;
    if (currentModifiers.contains(PlatformEvent::Modifier::MetaKey))
        modifiers |= NSEventModifierFlagCommand;
    if (currentModifiers.contains(PlatformEvent::Modifier::CapsLockKey))
        modifiers |= NSEventModifierFlagCapsLock;

    return modifiers;
}
#endif

static RetainPtr<NSKeyedUnarchiver> createUnarchiver(std::span<const uint8_t> span)
{
    RetainPtr data = toNSDataNoCopy(span, FreeWhenDone::No);
    RetainPtr unarchiver = adoptNS([[NSKeyedUnarchiver alloc] initForReadingFromData:data.get() error:nullptr]);
    unarchiver.get().decodingFailurePolicy = NSDecodingFailurePolicyRaiseException;
    return unarchiver;
}

static RetainPtr<NSKeyedUnarchiver> createUnarchiver(const API::Data& data)
{
    return createUnarchiver(data.span());
}

bool InjectedBundle::decodeBundleParameters(API::Data* bundleParameterDataPtr)
{
    if (!bundleParameterDataPtr)
        return true;

    auto unarchiver = createUnarchiver(*bundleParameterDataPtr);

    RetainPtr<NSDictionary> dictionary;
    @try {
        RetainPtr<id> decodedObject = [unarchiver.get() decodeObjectOfClasses:classesForCoder().get() forKey:@"parameters"];
        dictionary = dynamic_objc_cast<NSDictionary>(decodedObject.get());
        if (!dictionary) {
            RELEASE_LOG_ERROR(Process, "InjectedBundle::decodeBundleParameters failed - Resulting object was not an NSDictionary (was %{public}s)", decodedObject ? object_getClassName(decodedObject.get()) : "nil");
            return false;
        }
    } @catch (NSException *exception) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::decodeBundleParameters failed to decode bundle parameters: %{public}s -- %{public}s. The injected bundle's principal class likely needs to extend additionalClassesForParameterCoder to include the offending class.", exception.name.UTF8String, exception.reason.UTF8String);
        return false;
    }

    ASSERT(!m_bundleParameters || m_bundleParameters.get());
    m_bundleParameters = adoptNS([[WKWebProcessBundleParameters alloc] initWithDictionary:dictionary.get()]);
    return true;
}

bool InjectedBundle::initialize(const WebProcessCreationParameters& parameters, RefPtr<API::Object>&& initializationUserDataMoveIn)
{
    const RefPtr initializationUserData = WTF::move(initializationUserDataMoveIn);
    if (auto sandboxExtension = std::exchange(m_sandboxExtension, nullptr)) {
        if (!sandboxExtension->consumePermanently()) {
            RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - Could not consume bundle sandbox extension for [%{public}s]", makeUTF8CString(m_path));
            return false;
        }
    }

    m_platformBundle = adoptNS([[NSBundle alloc] initWithPath:m_path.createNSString().get()]);
    if (!m_platformBundle) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - Could not create the bundle for [%{public}s]", makeUTF8CString(m_path));
        return false;
    }

    WKBundleAdditionalClassesForParameterCoderFunctionPtr additionalClassesForParameterCoderFunction = nullptr;
    WKBundleInitializeFunctionPtr initializeFunction = nullptr;
    if (RetainPtr<NSString> executablePath = [m_platformBundle executablePath]) {
        auto fileSystemRepresentation = executablePath.get().fileSystemRepresentation;
        if (dlopen_preflight(fileSystemRepresentation)) {
            // We don't hold onto this handle anywhere more permanent since we never dlclose.
            if (void* handle = dlopen(fileSystemRepresentation, RTLD_LAZY | RTLD_GLOBAL | RTLD_FIRST)) {
                additionalClassesForParameterCoderFunction = std::bit_cast<WKBundleAdditionalClassesForParameterCoderFunctionPtr>(dlsym(handle, "WKBundleAdditionalClassesForParameterCoder"));
                initializeFunction = std::bit_cast<WKBundleInitializeFunctionPtr>(dlsym(handle, "WKBundleInitialize"));
            }
        }
    }

    RetainPtr cfBundle = adoptCF(CFBundleCreate(kCFAllocatorDefault, bridge_cast([m_platformBundle bundleURL])));

    if (!initializeFunction) {
        NSError *error = nil;
        if (![m_platformBundle preflightAndReturnError:&error]) {
            RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - preflightAndReturnError failed for [%{public}s]: %{public}@", makeUTF8CString(m_path), error);
            return false;
        }
        if (![m_platformBundle loadAndReturnError:&error]) {
            RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - loadAndReturnError failed for [%{public}s]: %{public}@", makeUTF8CString(m_path), error);
            return false;
        }
        initializeFunction = std::bit_cast<WKBundleInitializeFunctionPtr>(CFBundleGetFunctionPointerForName(cfBundle.get(), CFSTR("WKBundleInitialize")));
    }

    if (!additionalClassesForParameterCoderFunction)
        additionalClassesForParameterCoderFunction = std::bit_cast<WKBundleAdditionalClassesForParameterCoderFunctionPtr>(CFBundleGetFunctionPointerForName(cfBundle.get(), CFSTR("WKBundleAdditionalClassesForParameterCoder")));

    // Update list of valid classes for the parameter coder
    if (additionalClassesForParameterCoderFunction)
        additionalClassesForParameterCoderFunction(toAPI(this), toAPI(initializationUserData.get()));

#if PLATFORM(MAC)
    // Swizzle [NSEvent modiferFlags], since it always returns 0 when the WindowServer is blocked.
    Method method = class_getClassMethod([NSEvent class], @selector(modifierFlags));
    method_setImplementation(method, reinterpret_cast<IMP>(currentModifierFlags));
#endif

    // First check to see if the bundle has a WKBundleInitialize function.
    if (initializeFunction) {
        if (!decodeBundleParameters(protect(parameters.bundleParameterData)))
            return false;
        initializeFunction(toAPI(this), toAPI(initializationUserData.get()));
        return true;
    }

    // Otherwise, look to see if the bundle has a principal class
    RetainPtr<Class> principalClass = [m_platformBundle principalClass];
    if (!principalClass) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - No initialize function or principal class found in the bundle executable [%{public}s]", makeUTF8CString(m_path));
        return false;
    }

    if (![principalClass conformsToProtocol:@protocol(WKWebProcessPlugIn)]) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - Principal class %{public}s does not conform to the WKWebProcessPlugIn protocol", class_getName(principalClass.get()));
        return false;
    }

    RetainPtr instance = adoptNS((id<WKWebProcessPlugIn>)[(NSObject *)[principalClass alloc] init]);
    if (!instance) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - Could not initialize an instance of the principal class %{public}s", class_getName(principalClass.get()));
        return false;
    }

    RetainPtr plugInController = WebKit::wrapper(*this);
    [plugInController _setPrincipalClassInstance:instance.get()];

    if ([instance respondsToSelector:@selector(additionalClassesForParameterCoder)])
        [plugInController extendClassesForParameterCoder:[instance additionalClassesForParameterCoder]];

    if (!decodeBundleParameters(protect(parameters.bundleParameterData))) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::initialize failed - decodeBundleParameters returned false; %{public}s will not receive webProcessPlugIn:didCreateBrowserContextController: callbacks", class_getName(principalClass.get()));
        return false;
    }

    if ([instance respondsToSelector:@selector(webProcessPlugIn:initializeWithObject:)])
        [instance webProcessPlugIn:plugInController.get() initializeWithObject:nil];

    return true;
}

WKWebProcessBundleParameters *InjectedBundle::bundleParameters()
{
    // We must not return nil even if no parameters are currently set, in order to allow the client
    // to use KVO.
    if (!m_bundleParameters)
        m_bundleParameters = adoptNS([[WKWebProcessBundleParameters alloc] initWithDictionary:@{ }]);

    return m_bundleParameters.get();
}

void InjectedBundle::extendClassesForParameterCoder(API::Array& classes)
{
    size_t size = classes.size();

    RetainPtr mutableSet = adoptNS([classesForCoder() mutableCopy]);

    for (size_t i = 0; i < size; ++i) {
        RefPtr classNameString = classes.at<API::String>(i);
        if (!classNameString) {
            RELEASE_LOG_ERROR(Process, "InjectedBundle::extendClassesForParameterCoder - No class provided as argument %zu", i);
            break;
        }

        auto className = makeUTF8CString(classNameString->string());
        RetainPtr objectClass = objcLookUpClass(className);
        if (!objectClass) {
            RELEASE_LOG_ERROR(Process, "InjectedBundle::extendClassesForParameterCoder - Class %{public}s is not a valid Objective C class", className);
            break;
        }

        [mutableSet.get() addObject:objectClass.get()];
    }

    m_classesForCoder = mutableSet;
}

RetainPtr<NSSet> InjectedBundle::classesForCoder()
{
    if (!m_classesForCoder)
        m_classesForCoder = [NSSet setWithObjects:[NSArray class], [NSData class], [NSDate class], [NSDictionary class], [NSNull class], [NSNumber class], [NSSet class], [NSString class], [NSTimeZone class], [NSURL class], [NSUUID class], [WKBrowsingContextHandle class], nil];

    return m_classesForCoder;
}

void InjectedBundle::setBundleParameter(const String& key, std::span<const uint8_t> value)
{
    RetainPtr<id> parameter;
    auto unarchiver = createUnarchiver(value);
    @try {
        parameter = [unarchiver decodeObjectOfClasses:classesForCoder().get() forKey:@"parameter"];
    } @catch (NSException *exception) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::setBundleParameter failed to decode bundle parameter '%{public}s': %{public}s -- %{public}s", makeUTF8CString(key), exception.name.UTF8String, exception.reason.UTF8String);
        return;
    }

    if (!m_bundleParameters && parameter)
        m_bundleParameters = adoptNS([[WKWebProcessBundleParameters alloc] initWithDictionary:@{ }]);

    [m_bundleParameters setParameter:parameter.get() forKey:key.createNSString().get()];
}

void InjectedBundle::setBundleParameters(std::span<const uint8_t> value)
{
    RetainPtr<NSDictionary> parameters;
    auto unarchiver = createUnarchiver(value);
    @try {
        parameters = checked_objc_cast<NSDictionary>([unarchiver decodeObjectOfClasses:classesForCoder().get() forKey:@"parameters"]);
    } @catch (NSException *exception) {
        RELEASE_LOG_ERROR(Process, "InjectedBundle::setBundleParameters failed to decode bundle parameters: %{public}s -- %{public}s", exception.name.UTF8String, exception.reason.UTF8String);
    }

    if (!parameters)
        return;

    if (!m_bundleParameters) {
        m_bundleParameters = adoptNS([[WKWebProcessBundleParameters alloc] initWithDictionary:parameters.get()]);
        return;
    }

    [m_bundleParameters setParametersForKeyWithDictionary:parameters.get()];
}

} // namespace WebKit
