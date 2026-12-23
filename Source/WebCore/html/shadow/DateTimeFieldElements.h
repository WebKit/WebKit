/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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

#include "DateTimeNumericFieldElement.h"
#include "DateTimeSymbolicFieldElement.h"

namespace WebCore {

class DateTimeDayFieldElement final : public DateTimeNumericFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeDayFieldElement);

public:
    static DateTimeDayFieldElement& create(Document&, DateTimeFieldElementFieldOwner&);

private:
    DateTimeDayFieldElement(Document&, DateTimeFieldElementFieldOwner&);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeHourFieldElement final : public DateTimeNumericFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeHourFieldElement);

public:
    static DateTimeHourFieldElement& create(Document&, DateTimeFieldElementFieldOwner&, int minimum, int maximum);

private:
    DateTimeHourFieldElement(Document&, DateTimeFieldElementFieldOwner&, int minimum, int maximum);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeMeridiemFieldElement final : public DateTimeSymbolicFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeMeridiemFieldElement);

public:
    static DateTimeMeridiemFieldElement& create(Document&, DateTimeFieldElementFieldOwner&, const Vector<String>&);

private:
    DateTimeMeridiemFieldElement(Document&, DateTimeFieldElementFieldOwner&, const Vector<String>&);

    void updateAriaValueAttributes();
    // DateTimeFieldElement functions:
    void setEmptyValue(EventBehavior = DispatchNoEvent) final;
    void setValueAsDate(const DateComponents&) final;
    void setValueAsInteger(int, EventBehavior = DispatchNoEvent) final;

    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeMillisecondFieldElement final : public DateTimeNumericFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeMillisecondFieldElement);

public:
    static DateTimeMillisecondFieldElement& create(Document&, DateTimeFieldElementFieldOwner&);

private:
    DateTimeMillisecondFieldElement(Document&, DateTimeFieldElementFieldOwner&);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeMinuteFieldElement final : public DateTimeNumericFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeMinuteFieldElement);

public:
    static DateTimeMinuteFieldElement& create(Document&, DateTimeFieldElementFieldOwner&);

private:
    DateTimeMinuteFieldElement(Document&, DateTimeFieldElementFieldOwner&);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeMonthFieldElement final : public DateTimeNumericFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeMonthFieldElement);

public:
    static DateTimeMonthFieldElement& create(Document&, DateTimeFieldElementFieldOwner&);

private:
    DateTimeMonthFieldElement(Document&, DateTimeFieldElementFieldOwner&);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeSecondFieldElement final : public DateTimeNumericFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeSecondFieldElement);

public:
    static DateTimeSecondFieldElement& create(Document&, DateTimeFieldElementFieldOwner&);

private:
    DateTimeSecondFieldElement(Document&, DateTimeFieldElementFieldOwner&);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeSymbolicMonthFieldElement final : public DateTimeSymbolicFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeSymbolicMonthFieldElement);

public:
    static DateTimeSymbolicMonthFieldElement& create(Document&, DateTimeFieldElementFieldOwner&, const Vector<String>&);

private:
    DateTimeSymbolicMonthFieldElement(Document&, DateTimeFieldElementFieldOwner&, const Vector<String>&);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

class DateTimeYearFieldElement final : public DateTimeNumericFieldElement {
    WEBCORE_MAKE_NODE_ALLOCATED(DateTimeYearFieldElement);

public:
    static DateTimeYearFieldElement& create(Document&, DateTimeFieldElementFieldOwner&);

    void stepDown() final;
    void stepUp() final;

private:
    DateTimeYearFieldElement(Document&, DateTimeFieldElementFieldOwner&);

    // DateTimeFieldElement functions:
    void setValueAsDate(const DateComponents&) final;
    void populateDateTimeFieldsState(DateTimeFieldsState&, DateTimePlaceholderIfNoValue) final;
};

} // namespace WebCore
