/*
 * Copyright (C) 2025 Apple Inc. All rights reserved.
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
#import "JavaScriptEvaluationResultUIProcess.h"

#import "WKDOMNodeSnapshotInternal.h"
#import "WKJSHandleInternal.h"
#import "_WKJSHandle.h"
#import <wtf/Borrow.h>

namespace WebKit {

class ObjCExtractor {
public:
    using Map = JavaScriptEvaluationResult::Map;
    using ObjectMap = JavaScriptEvaluationResult::ObjectMap;
    using Value = JavaScriptEvaluationResult::Value;
    using EmptyType = JavaScriptEvaluationResult::EmptyType;

    NODELETE Map takeMap() { return WTF::move(m_map); }
    JSObjectID addObjectToMap(id);
    bool failed() const { return m_failed; }
private:
    Value toValue(id);

    Map m_map;
    HashMap<RetainPtr<id>, JSObjectID> m_objectsInMap;
    bool m_failed { false };
};

class ObjCInserter {
public:
    using ObjectMap = JavaScriptEvaluationResult::ObjectMap;
    using Value = JavaScriptEvaluationResult::Value;
    using EmptyType = JavaScriptEvaluationResult::EmptyType;

    using Dictionaries = Vector<std::pair<ObjectMap, RetainPtr<NSMutableDictionary>>>;
    using Arrays = Vector<std::pair<Vector<JSObjectID>, RetainPtr<NSMutableArray>>>;
    RetainPtr<id> toID(Value&&);
    Dictionaries takeDictionaries() { return WTF::move(m_dictionaries); }
    Arrays takeArrays() { return WTF::move(m_arrays); }
private:
    Dictionaries m_dictionaries;
    Arrays m_arrays;
};

RetainPtr<id> ObjCInserter::toID(Value&& root)
{
    return WTF::switchOn(WTF::move(root), [] (EmptyType type) -> RetainPtr<id> {
        switch (type) {
        case EmptyType::Null:
            return NSNull.null;
        case EmptyType::Undefined:
            break;
        }
        return nullptr;
    }, [] (bool value) -> RetainPtr<id> {
        return value ? @YES : @NO;
    }, [] (double value) -> RetainPtr<id> {
        return adoptNS([[NSNumber alloc] initWithDouble:value]);
    }, [] (String&& value) -> RetainPtr<id> {
        return value.createNSString();
    }, [] (Seconds value) -> RetainPtr<id> {
        return [NSDate dateWithTimeIntervalSince1970:value.seconds()];
    }, [&] (Vector<JSObjectID>&& vector) -> RetainPtr<id> {
        RetainPtr array = adoptNS([[NSMutableArray alloc] initWithCapacity:vector.size()]);
        m_arrays.append({ WTF::move(vector), array });
        return array;
    }, [&] (ObjectMap&& map) -> RetainPtr<id> {
        RetainPtr dictionary = adoptNS([[NSMutableDictionary alloc] initWithCapacity:map.size()]);
        m_dictionaries.append({ WTF::move(map), dictionary });
        return dictionary;
    }, [] (UniqueRef<JSHandleInfo>&& info) -> RetainPtr<id> {
        return wrapper(API::JSHandle::create(WTF::move(info.get())));
    }, [] (UniqueRef<WebCore::SerializedNode>&& serializedNode) -> RetainPtr<id> {
        return wrapper(API::SerializedNode::create(WTF::move(serializedNode.get())).get());
    });
}

RetainPtr<id> toID(JavaScriptEvaluationResult&& result)
{
    HashMap<JSObjectID, RetainPtr<id>> instantiatedObjects;
    ObjCInserter inserter;

    for (auto&& [identifier, value] : std::exchange(result.map(), { }))
        instantiatedObjects.add(identifier, inserter.toID(WTF::move(value)));

    for (auto [vector, array] : inserter.takeArrays()) {
        for (auto identifier : borrow(vector)) {
            if (RetainPtr element = instantiatedObjects.get(identifier))
                [array addObject:element.get()];
            else
                [array addObject:NSNull.null];
        }
    }

    for (auto [map, dictionary] : inserter.takeDictionaries()) {
        for (auto [keyIdentifier, valueIdentifier] : map) {
            RetainPtr key = instantiatedObjects.get(keyIdentifier);
            if (!key)
                continue;
            RetainPtr value = instantiatedObjects.get(valueIdentifier);
            if (!value)
                continue;
            [dictionary setObject:value.get() forKey:key.get()];
        }
    }

    return std::exchange(instantiatedObjects, { }).take(result.root());
}

auto ObjCExtractor::toValue(id object) -> Value
{
    ASSERT(object);

    if ([object isKindOfClass:NSNull.class])
        return EmptyType::Null;

    if ([object isKindOfClass:NSNumber.class]) {
        if (CFNumberGetType((CFNumberRef)object) == kCFNumberCharType) {
            if ([object isEqual:@YES])
                return true;
            if ([object isEqual:@NO])
                return false;
        }
        return [(NSNumber *)object doubleValue];
    }

    if (auto* nsString = dynamic_objc_cast<NSString>(object))
        return String(nsString);

    if ([object isKindOfClass:NSDate.class])
        return Seconds([(NSDate *)object timeIntervalSince1970]);

    if ([object isKindOfClass:NSArray.class]) {
        Vector<JSObjectID> vector;
        for (id element : (NSArray *)object)
            vector.append(addObjectToMap(element));
        return { WTF::move(vector) };
    }

    if ([object isKindOfClass:NSDictionary.class]) {
        ObjectMap map;
        [(NSDictionary *)object enumerateKeysAndObjectsUsingBlock:[&](id key, id value, BOOL *) {
            map.add(addObjectToMap(key), addObjectToMap(value));
        }];
        return { WTF::move(map) };
    }

    if ([object isKindOfClass:WKDOMNodeSnapshot.class])
        return makeUniqueRef<WebCore::SerializedNode>(((WKDOMNodeSnapshot *)object)->_node->coreSerializedNode());

    if ([object isKindOfClass:_WKJSHandle.class])
        return makeUniqueRef<JSHandleInfo>(((_WKJSHandle *)object)->_ref->info());

    m_failed = true;
    return EmptyType::Undefined;
}

JSObjectID ObjCExtractor::addObjectToMap(id object)
{
    ASSERT(object);

    if (auto existingIdentifier = m_objectsInMap.getOptional(object))
        return *existingIdentifier;

    auto identifier = JSObjectID::generate();
    m_objectsInMap.set(object, identifier);
    m_map.add(identifier, toValue(object));
    return identifier;
}

std::optional<JavaScriptEvaluationResult> extractJavaScriptEvaluationResult(id object)
{
    if (!object)
        return JavaScriptEvaluationResult::jsUndefined();

    ObjCExtractor extractor;
    auto root = extractor.addObjectToMap(object);
    if (extractor.failed())
        return std::nullopt;
    return JavaScriptEvaluationResult { root, extractor.takeMap() };
}

}
