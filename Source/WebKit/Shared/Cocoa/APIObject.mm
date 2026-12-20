/*
 * Copyright (C) 2013-2024 Apple Inc. All rights reserved.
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
#import "APIObject.h"

#import "WKNSArray.h"
#import "WKNSData.h"
#import "WKNSDictionary.h"
#import "WKNSError.h"
#import "WKNSNumber.h"
#import "WKNSString.h"
#import "WKNSURL.h"
#import "WKNSURLRequest.h"
#import "WKSecurityOriginInternal.h"
#import "_WKFrameHandleInternal.h"

static const size_t minimumObjectAlignment = alignof(std::max_align_t);
static_assert(minimumObjectAlignment >= alignof(void*), "Objects should always be at least pointer-aligned.");
static const size_t maximumExtraSpaceForAlignment = minimumObjectAlignment - alignof(void*);

namespace API {

void Object::ref() const
{
    SUPPRESS_UNRETAINED_ARG CFRetain(m_wrapper);
}

void Object::deref() const
{
    SUPPRESS_UNRETAINED_ARG CFRelease(m_wrapper);
}

// Use a raw CFTypeRef to avoid ARC retain/release traffic before the object is fully constructed.
CFTypeRef Object::allocateWrapper(Class cls)
{
    return reinterpret_cast<CFTypeRef (*)(Class, SEL)>(objc_msgSend)(cls, @selector(alloc));
}

CFTypeRef Object::allocateWKObject(Class cls, size_t size)
{
    return reinterpret_cast<CFTypeRef (*)(Class, size_t)>(reinterpret_cast<void (*)()>(class_createInstance))(cls, size + maximumExtraSpaceForAlignment);
}

API::Object& Object::fromWKObjectExtraSpace(id <WKObject> obj)
{
    size_t size = sizeof(API::Object);
    size_t spaceAvailable = size + maximumExtraSpaceForAlignment;
    void* indexedIvars = object_getIndexedIvars(obj);
    return *static_cast<API::Object*>(std::align(minimumObjectAlignment, size, indexedIvars, spaceAvailable));
}

void* Object::registerWrapperUnderConstruction(CFTypeRef wrapper)
{
    SUPPRESS_UNRETAINED_LOCAL __unsafe_unretained id<WKObject> object = (__bridge id<WKObject>)wrapper;
    apiObjectsUnderConstruction().add(&object._apiObject, wrapper);
    return &object._apiObject;
}

void* Object::newObject(size_t size, Type type)
{
    ASSERT(wrapperOwner(type) == WrapperOwner::Shared);

    SUPPRESS_UNRETAINED_LOCAL CFTypeRef wrapper = nullptr;

    // Wrappers that inherit from WKObject store the API::Object in their extra bytes, so they are
    // allocated using NSAllocatedObject. The other wrapper classes contain inline storage for the
    // API::Object, so they are allocated using +alloc.

    switch (type) {
    case Type::Array:
        static_assert(wrapperOwner(Type::Array) == WrapperOwner::Shared);
        wrapper = allocateWrapper(WKNSArray.class);
        break;

    case Type::Boolean:
    case Type::Double:
    case Type::UInt64:
    case Type::Int64:
        static_assert(wrapperOwner(Type::Boolean) == WrapperOwner::Shared);
        static_assert(wrapperOwner(Type::Double) == WrapperOwner::Shared);
        static_assert(wrapperOwner(Type::UInt64) == WrapperOwner::Shared);
        static_assert(wrapperOwner(Type::Int64) == WrapperOwner::Shared);
        wrapper = allocateWrapper(WKNSNumber.class);
        ((__bridge WKNSNumber *)wrapper)->_type = type;
        break;

    case Type::Data:
        static_assert(wrapperOwner(Type::Data) == WrapperOwner::Shared);
        wrapper = allocateWrapper(WKNSData.class);
        break;

    case Type::Dictionary:
        static_assert(wrapperOwner(Type::Dictionary) == WrapperOwner::Shared);
        wrapper = allocateWrapper(WKNSDictionary.class);
        break;

    case Type::Error:
        static_assert(wrapperOwner(Type::Error) == WrapperOwner::Shared);
        wrapper = allocateWKObject([WKNSError class], size);
        break;

    case Type::FrameHandle:
        static_assert(wrapperOwner(Type::FrameHandle) == WrapperOwner::Shared);
        wrapper = allocateWrapper(_WKFrameHandle.class);
        break;

    case Type::SecurityOrigin:
        static_assert(wrapperOwner(Type::SecurityOrigin) == WrapperOwner::Shared);
        wrapper = allocateWrapper(WKSecurityOrigin.class);
        break;

    case Type::String:
        static_assert(wrapperOwner(Type::String) == WrapperOwner::Shared);
        wrapper = allocateWKObject([WKNSString class], size);
        break;

    case Type::URL:
        static_assert(wrapperOwner(Type::URL) == WrapperOwner::Shared);
        wrapper = allocateWKObject([WKNSURL class], size);
        break;

    case Type::URLRequest:
        static_assert(wrapperOwner(Type::URLRequest) == WrapperOwner::Shared);
        wrapper = allocateWKObject([WKNSURLRequest class], size);
        break;

    default:
        wrapper = allocateWKObject([WKObject class], size);
        break;
    }

    return registerWrapperUnderConstruction(wrapper);
}

void* Object::wrap(API::Object* object)
{
    if (!object)
        return nullptr;

    return (__bridge void*)object->wrapper();
}

API::Object* Object::unwrap(void* object)
{
    if (!object)
        return nullptr;

    return &((__bridge id <WKObject>)object)._apiObject;
}

RetainPtr<NSObject<NSSecureCoding>> Object::toNSObject()
{
    switch (type()) {
    case Object::Type::Dictionary: {
        auto& dictionary = downcast<API::Dictionary>(*this);
        auto result = adoptNS([[NSMutableDictionary alloc] initWithCapacity:dictionary.size()]);
        for (auto& pair : dictionary.map()) {
            if (auto nsObject = pair.value ? Ref { *pair.value }->toNSObject() : RetainPtr<NSObject<NSSecureCoding>>())
                [result setObject:nsObject.get() forKey:pair.key.createNSString().get()];
        }
        return result;
    }
    case Object::Type::Array: {
        auto& array = downcast<API::Array>(*this);
        auto result = adoptNS([[NSMutableArray alloc] initWithCapacity:array.size()]);
        for (RefPtr element : array.elements()) {
            if (auto nsObject = element ? element->toNSObject() : RetainPtr<NSObject<NSSecureCoding>>())
                [result addObject:nsObject.get()];
        }
        return result;
    }
    case Object::Type::Double:
        return adoptNS([[NSNumber alloc] initWithDouble:downcast<API::Double>(*this).value()]);
    case Object::Type::Boolean:
        return adoptNS([[NSNumber alloc] initWithBool:downcast<API::Boolean>(*this).value()]);
    case Object::Type::UInt64:
        return adoptNS([[NSNumber alloc] initWithUnsignedLongLong:downcast<API::UInt64>(*this).value()]);
    case Object::Type::Int64:
        return adoptNS([[NSNumber alloc] initWithLongLong:downcast<API::Int64>(*this).value()]);
    case Object::Type::Data:
        return API::wrapper(downcast<API::Data>(*this));
    case Object::Type::String:
        return downcast<API::String>(*this).string().createNSString();
    default:
        // Other API::Object::Types are intentionally not supported.
        break;
    }
    return nullptr;
}

RefPtr<API::Object> Object::fromNSObject(id object)
{
    if (auto *str = dynamic_objc_cast<NSString>(object))
        return API::String::create(str);
    if (auto *data = dynamic_objc_cast<NSData>(object))
        return API::Data::createWithoutCopying(data);
    if (auto *number = dynamic_objc_cast<NSNumber>(object))
        return API::Double::create([number doubleValue]);
    if (auto *array = dynamic_objc_cast<NSArray>(object)) {
        Vector<RefPtr<API::Object>> result(ReserveCapacityTag { }, array.count);
        for (id member in array) {
            if (auto memberObject = fromNSObject(member))
                result.append(WTF::move(memberObject));
        }
        return API::Array::create(WTF::move(result));
    }
    if (auto *dictionary = dynamic_objc_cast<NSDictionary>(object)) {
        __block HashMap<WTF::String, RefPtr<API::Object>> result;
        [dictionary enumerateKeysAndObjectsUsingBlock:^(NSString *key, id value, BOOL *stop) {
            if (auto valueObject = fromNSObject(value); valueObject && [key isKindOfClass:NSString.class])
                result.add(key, WTF::move(valueObject));
        }];
        return API::Dictionary::create(WTF::move(result));
    }
    // Other NSObject types are intentionally not supported.
    return nullptr;
}

} // namespace API
