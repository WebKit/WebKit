/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InspectorHistory.h"

#include "ExceptionOr.h"
#include "Node.h"
#include <wtf/Borrow.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorHistory);
WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorHistory::Action);

class UndoableStateMark : public InspectorHistory::Action {
private:
    ExceptionOr<void> perform() final { return { }; }
    ExceptionOr<void> undo() final { return { }; }
    ExceptionOr<void> redo() final { return { }; }
    bool isUndoableStateMark() const final { return true; }
};

ExceptionOr<void> InspectorHistory::perform(std::unique_ptr<Action> action, NOESCAPE const Function<void()>& didPerform)
{
    auto performResult = action->perform();
    if (performResult.hasException())
        return performResult.releaseException();

    if (didPerform)
        didPerform();

    if (!action->mergeId().isEmpty() && m_afterLastActionIndex > 0 && action->mergeId() == borrow(m_history)[m_afterLastActionIndex - 1]->mergeId())
        borrow(m_history)[m_afterLastActionIndex - 1]->merge(WTF::move(action));
    else {
        m_history.resize(m_afterLastActionIndex);
        m_history.append(WTF::move(action));
        ++m_afterLastActionIndex;
    }
    return { };
}

void InspectorHistory::markUndoableState()
{
    perform(makeUnique<UndoableStateMark>());
}

ExceptionOr<void> InspectorHistory::undo()
{
    std::optional<Exception> exception;
    {
        Borrow history { m_history };
        while (m_afterLastActionIndex > 0 && history[m_afterLastActionIndex - 1]->isUndoableStateMark())
            --m_afterLastActionIndex;

        while (m_afterLastActionIndex > 0) {
            auto& action = *history[m_afterLastActionIndex - 1];
            auto undoResult = action.undo();
            if (undoResult.hasException()) {
                exception = undoResult.releaseException();
                break;
            }
            --m_afterLastActionIndex;
            if (action.isUndoableStateMark())
                break;
        }
    }

    if (exception) {
        reset();
        return WTF::move(*exception);
    }
    return { };
}

ExceptionOr<void> InspectorHistory::redo()
{
    std::optional<Exception> exception;
    {
        Borrow history { m_history };
        while (m_afterLastActionIndex < history->size() && history[m_afterLastActionIndex]->isUndoableStateMark())
            ++m_afterLastActionIndex;

        while (m_afterLastActionIndex < history->size()) {
            auto& action = *history[m_afterLastActionIndex];
            auto redoResult = action.redo();
            if (redoResult.hasException()) {
                exception = redoResult.releaseException();
                break;
            }
            ++m_afterLastActionIndex;
            if (action.isUndoableStateMark())
                break;
        }
    }

    if (exception) {
        reset();
        return WTF::move(*exception);
    }
    return { };
}

void InspectorHistory::reset()
{
    m_afterLastActionIndex = 0;
    m_history.clear();
}

} // namespace WebCore
