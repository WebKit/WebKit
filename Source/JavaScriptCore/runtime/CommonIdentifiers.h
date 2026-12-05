/*
 *  Copyright (C) 2003-2023 Apple Inc. All rights reserved.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 *  You should have received a copy of the GNU Library General Public License
 *  along with this library; see the file COPYING.LIB.  If not, write to
 *  the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 *  Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <JavaScriptCore/Identifier.h>
#include <wtf/Lock.h>
#include <wtf/Noncopyable.h>
#include <wtf/Ref.h>
#include <wtf/TZoneMalloc.h>

// MarkedArgumentBuffer of property names, passed to a macro so we can do set them up various
// ways without repeating the list.
#define JSC_COMMON_IDENTIFIERS_EACH_PROPERTY_NAME(macro) \
    macro(Array) \
    macro(ArrayBuffer) \
    macro(Atomics) \
    macro(BYTES_PER_ELEMENT) \
    macro(BigInt) \
    macro(Boolean) \
    macro(Collator) \
    macro(DurationFormat) \
    macro(Date) \
    macro(DateTimeFormat) \
    macro(DisplayNames) \
    macro(Error) \
    macro(EvalError) \
    macro(Function) \
    macro(Infinity) \
    macro(Intl) \
    macro(Iterator) \
    macro(ListFormat) \
    macro(Loader) \
    macro(Locale) \
    macro(Map) \
    macro(NaN) \
    macro(Number) \
    macro(NumberFormat) \
    macro(Object) \
    macro(PluralRules) \
    macro(Promise) \
    macro(Reflect) \
    macro(RegExp) \
    macro(RelativeTimeFormat) \
    macro(Segmenter) \
    macro(Set) \
    macro(SharedArrayBuffer) \
    macro(String) \
    macro(Symbol) \
    macro(Temporal) \
    macro(__defineGetter__) \
    macro(__defineSetter__) \
    macro(__lookupGetter__) \
    macro(__lookupSetter__) \
    macro(add) \
    macro(additionalJettisonReason) \
    macro(alphabet) \
    macro(anonymous) \
    macro(arguments) \
    macro(as) \
    macro(async) \
    macro(back) \
    macro(bind) \
    macro(byteLength) \
    macro(byteOffset) \
    macro(bytecode) \
    macro(bytecodeIndex) \
    macro(bytecodes) \
    macro(bytecodesID) \
    macro(calendar) \
    macro(calendarName) \
    macro(callee) \
    macro(caller) \
    macro(captureStackTrace) \
    macro(caseFirst) \
    macro(cause) \
    macro(clear) \
    macro(collation) \
    macro(column) \
    macro(compilationKind) \
    macro(compilationUID) \
    macro(compilations) \
    macro(compile) \
    macro(configurable) \
    macro(construct) \
    macro(constructor) \
    macro(count) \
    macro(counters) \
    macro(copyWithin) \
    macro(dateStyle) \
    macro(day) \
    macro(days) \
    macro(daysDisplay) \
    macro(dayPeriod) \
    macro(defineProperty) \
    macro(description) \
    macro(descriptions) \
    macro(detached) \
    macro(detail) \
    macro(disambiguation) \
    macro(displayName) \
    macro(done) \
    macro(dotAll) \
    macro(enumerable) \
    macro(era) \
    macro(eraYear) \
    macro(errors) \
    macro(eval) \
    macro(events) \
    macro(exec) \
    macro(executionCount) \
    macro(exitKind) \
    macro(exports) \
    macro(fallback) \
    macro(fill) \
    macro(flags) \
    macro(firstDayOfWeek) \
    macro(forEach) \
    macro(formatMatcher) \
    macro(formatToParts) \
    macro(forward) \
    macro(fractionalDigits) \
    macro(fractionalSecondDigits) \
    macro(from) \
    macro(fromCharCode) \
    macro(get) \
    macro(getOwnPropertyDescriptor) \
    macro(getPrototypeOf) \
    macro(global) \
    macro(go) \
    macro(granularity) \
    macro(groups) \
    macro(grow) \
    macro(growable) \
    macro(has) \
    macro(hasIndices) \
    macro(hasOwnProperty) \
    macro(hash) \
    macro(hour) \
    macro(hours) \
    macro(hoursDisplay) \
    macro(hourCycle) \
    macro(hour12) \
    macro(id) \
    macro(ignoreCase) \
    macro(ignorePunctuation) \
    macro(includes) \
    macro(index) \
    macro(indices) \
    macro(inferredName) \
    macro(input) \
    macro(isoDay) \
    macro(isoHour) \
    macro(isoMicrosecond) \
    macro(isoMillisecond) \
    macro(isoMinute) \
    macro(isoMonth) \
    macro(isoNanosecond) \
    macro(isoSecond) \
    macro(isoYear) \
    macro(instructionCount) \
    macro(isEnabled) \
    macro(isExtensible) \
    macro(isPrototypeOf) \
    macro(isRawJSON) \
    macro(isView) \
    macro(isWatchpoint) \
    macro(isWordLike) \
    macro(jettisonReason) \
    macro(join) \
    macro(language) \
    macro(languageDisplay) \
    macro(largestUnit) \
    macro(lastChunkHandling) \
    macro(lastIndex) \
    macro(length) \
    macro(line) \
    macro(locale) \
    macro(localeMatcher) \
    macro(maxByteLength) \
    macro(maximumFractionDigits) \
    macro(maximumSignificantDigits) \
    macro(message) \
    macro(microsecond) \
    macro(microseconds) \
    macro(microsecondsDisplay) \
    macro(millisecond) \
    macro(milliseconds) \
    macro(millisecondsDisplay) \
    macro(minimumFractionDigits) \
    macro(minimumIntegerDigits) \
    macro(minimumSignificantDigits) \
    macro(minute) \
    macro(minutes) \
    macro(minutesDisplay) \
    macro(month) \
    macro(monthCode) \
    macro(months) \
    macro(monthsDisplay) \
    macro(multiline) \
    macro(name) \
    macro(nanosecond) \
    macro(nanoseconds) \
    macro(nanosecondsDisplay) \
    macro(next) \
    macro(now) \
    macro(numInlinedCalls) \
    macro(numInlinedGetByIds) \
    macro(numInlinedPutByIds) \
    macro(numberingSystem) \
    macro(numeric) \
    macro(of) \
    macro(omitPadding) \
    macro(offset) \
    macro(opcode) \
    macro(origin) \
    macro(osrExitSites) \
    macro(osrExits) \
    macro(overflow) \
    macro(ownKeys) \
    macro(parse) \
    macro(parseInt) \
    macro(parseFloat) \
    macro(pluralCategories) \
    macro(preventExtensions) \
    macro(profiledBytecodes) \
    macro(propertyIsEnumerable) \
    macro(prototype) \
    macro(proxy) \
    macro(raw) \
    macro(rawJSON) \
    macro(read) \
    macro(region) \
    macro(replace) \
    macro(variants) \
    macro(resizable) \
    macro(resize) \
    macro(resolve) \
    macro(reject) \
    macro(reason) \
    macro(revoke) \
    macro(roundingIncrement) \
    macro(roundingMode) \
    macro(roundingPriority) \
    macro(script) \
    macro(second) \
    macro(seconds) \
    macro(secondsDisplay) \
    macro(segment) \
    macro(selectRange) \
    macro(sensitivity) \
    macro(set) \
    macro(setPrototypeOf) \
    macro(size) \
    macro(slice) \
    macro(smallestUnit) \
    macro(sort) \
    macro(source) \
    macro(sourceCode) \
    macro(sourceURL) \
    macro(stack) \
    macro(stackTraceLimit) \
    macro(status) \
    macro(sticky) \
    macro(style) \
    macro(subarray) \
    macro(summary) \
    macro(target) \
    macro(test) \
    macro(then) \
    macro(time) \
    macro(timeStyle) \
    macro(timeZone) \
    macro(timeZoneName) \
    macro(toArray) \
    macro(toExponential) \
    macro(toFixed) \
    macro(toISOString) \
    macro(toJSON) \
    macro(toLocaleString) \
    macro(toPrecision) \
    macro(toReversed) \
    macro(toSorted) \
    macro(toSpliced) \
    macro(toString) \
    macro(toTemporalInstant) \
    macro(trailingZeroDisplay) \
    macro(transfer) \
    macro(transferToFixedLength) \
    macro(type) \
    macro(uid) \
    macro(unicode) \
    macro(unicodeSets) \
    macro(unit) \
    macro(usage) \
    macro(value) \
    macro(valueOf) \
    macro(week) \
    macro(weekday) \
    macro(weeks) \
    macro(weeksDisplay) \
    macro(with) \
    macro(writable) \
    macro(written) \
    macro(year) \
    macro(years) \
    macro(yearsDisplay) \
    macro(error) \
    macro(suppressed) \
    macro(SuppressedError) \
    macro(DisposableStack) \
    macro(adopt) \
    macro(disposed) \
    macro(dispose) \
    macro(use) \
    macro(move) \
    macro(AsyncDisposableStack) \
    macro(disposeAsync) \
    macro(keys) \
    macro(flat) \
    macro(promise) \
    macro(resumeMode) \
    macro(substring) \
    macro(trimStart) \
    macro(trimLeft) \
    macro(trimEnd) \
    macro(trimRight) \
    macro(reverse) \
    macro(splice) \
    macro(unshift) \
    macro(lastIndexOf) \
    macro(hasInstance) \
    macro(isConcatSpreadable) \
    macro(asyncIterator) \
    macro(iterator) \
    macro(match) \
    macro(matchAll) \
    macro(search) \
    macro(species) \
    macro(split) \
    macro(toPrimitive) \
    macro(toStringTag) \
    macro(unscopables) \
    macro(asyncDispose) \
    macro(EPSILON) \
    macro(MAX_VALUE) \
    macro(MIN_VALUE) \
    macro(MAX_SAFE_INTEGER) \
    macro(MIN_SAFE_INTEGER) \
    macro(NEGATIVE_INFINITY) \
    macro(POSITIVE_INFINITY) \
    macro(isPromise) \
    macro(abs) \
    macro(cbrt) \
    macro(max) \
    macro(pow) \
    macro(sign) \
    macro(sqrt) \
    macro(WebAssembly) \
    macro(Suspending) \
    macro(SuspendError) \
    macro(compileStreaming) \
    macro(instantiateStreaming) \
    macro(JSTag) \
    macro(promising) \
    macro(__enableSamplingProfiler) \
    macro(__disableSamplingProfiler) \
    macro(__dumpAndClearSamplingProfilerSamples) \
    macro(__enableSuperSampler) \
    macro(__disableSuperSampler) \
    macro(__tracePointStart) \
    macro(__tracePointStop) \
    macro(__signpostStart) \
    macro(__signpostStop) \
    macro(E) \
    macro(LN2) \
    macro(LN10) \
    macro(LOG2E) \
    macro(LOG10E) \
    macro(PI) \
    macro(SQRT1_2) \
    macro(SQRT2) \
    macro(acos) \
    macro(acosh) \
    macro(asin) \
    macro(asinh) \
    macro(atan) \
    macro(atanh) \
    macro(atan2) \
    macro(ceil) \
    macro(clz32) \
    macro(cos) \
    macro(cosh) \
    macro(exp) \
    macro(expm1) \
    macro(floor) \
    macro(fround) \
    macro(hypot) \
    macro(log) \
    macro(log10) \
    macro(log1p) \
    macro(log2) \
    macro(random) \
    macro(round) \
    macro(sin) \
    macro(sinh) \
    macro(tan) \
    macro(tanh) \
    macro(trunc) \
    macro(imul) \
    macro(f16round) \
    macro(sumPrecise) \
    macro(buffer) \
    macro(fromBase64) \
    macro(fromHex) \
    macro(setFromBase64) \
    macro(setFromHex) \
    macro(toBase64) \
    macro(toHex) \
    macro(intersection) \
    macro(difference) \
    macro(symmetricDifference) \
    macro(isSubsetOf) \
    macro(isSupersetOf) \
    macro(isDisjointFrom) \
    macro(getOrInsert) \
    macro(getOrInsertComputed) \
    macro(isError) \
    macro(revocable) \
    macro(compareExchange) \
    macro(exchange) \
    macro(isLockFree) \
    macro(load) \
    macro(notify) \
    macro(store) \
    macro(sub) \
    macro(wait) \
    macro(pause) \
    macro(waitAsync) \
    macro(toUTCString) \
    macro(toGMTString) \
    macro(debug) \
    macro(info) \
    macro(warn) \
    macro(dir) \
    macro(dirxml) \
    macro(table) \
    macro(trace) \
    macro(countReset) \
    macro(profile) \
    macro(profileEnd) \
    macro(timeLog) \
    macro(timeEnd) \
    macro(timeStamp) \
    macro(takeHeapSnapshot) \
    macro(group) \
    macro(groupCollapsed) \
    macro(groupEnd) \
    macro(record) \
    macro(recordEnd) \
    macro(screenshot) \

#define JSC_COMMON_IDENTIFIERS_EACH_PRIVATE_FIELD(macro) \
    macro(constructor)

#define JSC_COMMON_IDENTIFIERS_EACH_KEYWORD(macro) \
    macro(await) \
    macro(break) \
    macro(case) \
    macro(catch) \
    macro(class) \
    macro(const) \
    macro(continue) \
    macro(debugger) \
    macro(default) \
    macro(defer) \
    macro(delete) \
    macro(do) \
    macro(else) \
    macro(enum) \
    macro(export) \
    macro(extends) \
    macro(false) \
    macro(finally) \
    macro(for) \
    macro(function) \
    macro(if) \
    macro(implements) \
    macro(import) \
    macro(in) \
    macro(instanceof) \
    macro(interface) \
    macro(let) \
    macro(new) \
    macro(null) \
    macro(package) \
    macro(private) \
    macro(protected) \
    macro(public) \
    macro(return) \
    macro(static) \
    macro(super) \
    macro(switch) \
    macro(this) \
    macro(throw) \
    macro(true) \
    macro(try) \
    macro(typeof) \
    macro(undefined) \
    macro(var) \
    macro(void) \
    macro(while) \
    macro(with) \
    macro(yield)

#define JSC_COMMON_PRIVATE_IDENTIFIERS_EACH_WELL_KNOWN_SYMBOL(macro) \
    macro(hasInstance) \
    macro(isConcatSpreadable) \
    macro(asyncIterator) \
    macro(iterator) \
    macro(match) \
    macro(matchAll) \
    macro(replace) \
    macro(search) \
    macro(species) \
    macro(split) \
    macro(toPrimitive) \
    macro(toStringTag) \
    macro(unscopables)

#define JSC_COMMON_PRIVATE_IDENTIFIERS_EACH_EXPLICIT_RESOURCE_MANAGEMENT_WELL_KNOWN_SYMBOL(macro) \
    macro(dispose) \
    macro(asyncDispose)

#define JSC_PARSER_PRIVATE_NAMES(macro) \
    macro(generator) \
    macro(generatorState) \
    macro(generatorValue) \
    macro(generatorResumeMode) \
    macro(meta) \
    macro(starDefault) \
    macro(starNamespace) \
    macro(undefined) \

namespace JSC {
    
    class BuiltinNames;
    struct SmallStringAtoms;
    
    class CommonIdentifiers {
        WTF_MAKE_NONCOPYABLE(CommonIdentifiers);
        WTF_MAKE_TZONE_ALLOCATED(CommonIdentifiers);
    private:
        CommonIdentifiers();
        ~CommonIdentifiers();

    public:
        JS_EXPORT_PRIVATE static Ref<const CommonIdentifiers> ensureShared();
        JS_EXPORT_PRIVATE void ref() const;
        JS_EXPORT_PRIVATE void deref() const;

        const BuiltinNames& builtinNames() const LIFETIME_BOUND { return *m_builtinNames; }
        const SmallStringAtoms& smallStringAtoms() const LIFETIME_BOUND { return *m_smallStringAtoms; }
        const Identifier nullIdentifier;
        const Identifier emptyIdentifier;
        const Identifier underscoreProto;
        const Identifier useStrictIdentifier;
        const Identifier negativeOneIdentifier;
        const Identifier usingIdentifier;
        const Identifier derefIdentifier;
        const Identifier andIdentifier;
        const Identifier orIdentifier;
        const Identifier xorIdentifier;
        const Identifier unionIdentifier;
    private:
        static Lock s_sharedLock;
        static const CommonIdentifiers* s_shared WTF_GUARDED_BY_LOCK(s_sharedLock);
        mutable unsigned m_refCount WTF_GUARDED_BY_LOCK(s_sharedLock) { 0 };
        std::unique_ptr<BuiltinNames> m_builtinNames;
        std::unique_ptr<SmallStringAtoms> m_smallStringAtoms;

    public:

#define JSC_IDENTIFIER_DECLARE_PARSER_PRIVATE_NAME(name) const Identifier name##PrivateName;
        JSC_PARSER_PRIVATE_NAMES(JSC_IDENTIFIER_DECLARE_PARSER_PRIVATE_NAME)
#undef JSC_IDENTIFIER_DECLARE_PARSER_PRIVATE_NAME
        
#define JSC_IDENTIFIER_DECLARE_KEYWORD_NAME_GLOBAL(name) const Identifier name##Keyword;
        JSC_COMMON_IDENTIFIERS_EACH_KEYWORD(JSC_IDENTIFIER_DECLARE_KEYWORD_NAME_GLOBAL)
#undef JSC_IDENTIFIER_DECLARE_KEYWORD_NAME_GLOBAL
        
#define JSC_IDENTIFIER_DECLARE_PROPERTY_NAME_GLOBAL(name) const Identifier name;
        JSC_COMMON_IDENTIFIERS_EACH_PROPERTY_NAME(JSC_IDENTIFIER_DECLARE_PROPERTY_NAME_GLOBAL)
#undef JSC_IDENTIFIER_DECLARE_PROPERTY_NAME_GLOBAL

#define JSC_IDENTIFIER_DECLARE_PRIVATE_WELL_KNOWN_SYMBOL_GLOBAL(name) const Identifier name##Symbol;
        JSC_COMMON_PRIVATE_IDENTIFIERS_EACH_WELL_KNOWN_SYMBOL(JSC_IDENTIFIER_DECLARE_PRIVATE_WELL_KNOWN_SYMBOL_GLOBAL)
        JSC_COMMON_PRIVATE_IDENTIFIERS_EACH_EXPLICIT_RESOURCE_MANAGEMENT_WELL_KNOWN_SYMBOL(JSC_IDENTIFIER_DECLARE_PRIVATE_WELL_KNOWN_SYMBOL_GLOBAL)
#undef JSC_IDENTIFIER_DECLARE_PRIVATE_WELL_KNOWN_SYMBOL_GLOBAL

#define JSC_IDENTIFIER_DECLARE_PRIVATE_FIELD_GLOBAL(name) const Identifier name##PrivateField;
        JSC_COMMON_IDENTIFIERS_EACH_PRIVATE_FIELD(JSC_IDENTIFIER_DECLARE_PRIVATE_FIELD_GLOBAL)
#undef JSC_IDENTIFIER_DECLARE_PRIVATE_FIELD_GLOBAL
    };

} // namespace JSC
