/*
 * Copyright (C) 2024-2025 Apple Inc. All rights reserved.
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
#include "WritingToolsCompositionCommand.h"

#include "Editing.h"
#include "FrameSelection.h"
#include "Range.h"
#include "ReplaceSelectionCommand.h"
#include "TextIterator.h"
#include "VisibleUnits.h"

namespace WebCore {

WritingToolsCompositionCommand::WritingToolsCompositionCommand(Ref<Document>&& document, const SimpleRange& endingContextRange)
    : CompositeEditCommand(WTF::move(document), EditAction::InsertReplacement)
    , m_endingContextRange(endingContextRange)
    , m_currentContextRange(endingContextRange)
{
}

static bool isNonEditablePosition(const VisiblePosition& position)
{
    return position.isNotNull() && !isEditablePosition(position.deepEquivalent());
}

struct RangeToReplaceBesideNonEditableContent {
    SimpleRange innerRange;
    String leadingText;
    String trailingText;
};

static std::optional<RangeToReplaceBesideNonEditableContent> rangeToReplaceBesideNonEditableContent(const SimpleRange& range)
{
    if (range.collapsed())
        return std::nullopt;

    auto [start, end] = makeVisiblePositionRange(range);
    if (start.isNull() || end.isNull())
        return std::nullopt;

    if (!isEditablePosition(start.deepEquivalent()) || !isEditablePosition(end.deepEquivalent()))
        return std::nullopt;

    // ReplaceSelectionCommand may merge the new contents to these positions.
    bool keepsFirstCharacter = isNonEditablePosition(start.previous(EditingBoundaryCrossingRule::CanCross));
    bool keepsLastCharacter = isNonEditablePosition(end.next(EditingBoundaryCrossingRule::CanCross));
    if (!keepsFirstCharacter && !keepsLastCharacter)
        return std::nullopt;

    auto innerStart = keepsFirstCharacter ? start.next(EditingBoundaryCrossingRule::CannotCross) : start;
    auto innerEnd = keepsLastCharacter ? end.previous(EditingBoundaryCrossingRule::CannotCross) : end;
    if (innerStart.isNull() || innerEnd.isNull() || innerStart > innerEnd)
        return std::nullopt;

    auto innerRange = makeSimpleRange(innerStart, innerEnd);
    if (!innerRange)
        return std::nullopt;

    return { { *innerRange, plainText({ range.start, innerRange->start }), plainText({ innerRange->end, range.end }) } };
}

void WritingToolsCompositionCommand::replaceContentsOfRangeWithFragment(RefPtr<DocumentFragment>&& fragment, const SimpleRange& range, MatchStyle matchStyle, State state)
{
    auto contextRange = m_currentContextRange;

    auto contextRangeCount = characterCount(contextRange);
    auto resolvedCharacterRange = characterRange(contextRange, range);

    OptionSet<ReplaceSelectionCommand::CommandOption> options { ReplaceSelectionCommand::PreventNesting, ReplaceSelectionCommand::SanitizeFragment, ReplaceSelectionCommand::SelectReplacement };
    if (matchStyle == MatchStyle::Yes)
        options.add(ReplaceSelectionCommand::MatchStyle);

    bool isFirstReplacement = m_commands.isEmpty();
    auto startingSelection = this->startingSelection();

    if (auto rangeToReplace = rangeToReplaceBesideNonEditableContent(range)) {
        VisibleSelection selectionToReplace { range };

        applyCommandToComposite(ReplaceSelectionCommand::create(document(), WTF::move(fragment), options, EditAction::InsertReplacement), rangeToReplace->innerRange);

        if (RefPtr insertedRange = createLiveRange(endingSelection().firstRange())) {
            if (!rangeToReplace->trailingText.isEmpty()) {
                VisiblePosition insertedEnd { makeContainerOffsetPosition(makeSimpleRange(*insertedRange).end) };
                if (auto keptRange = makeSimpleRange(insertedEnd, insertedEnd.next(EditingBoundaryCrossingRule::CannotCross)); keptRange && plainText(*keptRange) == rangeToReplace->trailingText)
                    deleteSelection(VisibleSelection { *keptRange }, false, true, false, false);
            }

            if (!rangeToReplace->leadingText.isEmpty()) {
                VisiblePosition insertedStart { makeContainerOffsetPosition(makeSimpleRange(*insertedRange).start) };
                if (auto keptRange = makeSimpleRange(insertedStart.previous(EditingBoundaryCrossingRule::CannotCross), insertedStart); keptRange && plainText(*keptRange) == rangeToReplace->leadingText)
                    deleteSelection(VisibleSelection { *keptRange }, false, true, false, false);
            }

            setEndingSelection(VisibleSelection { makeSimpleRange(*insertedRange) });
        }

        setStartingSelection(selectionToReplace);
    } else
        applyCommandToComposite(ReplaceSelectionCommand::create(document(), WTF::move(fragment), options, EditAction::InsertReplacement), range);

    if (!isFirstReplacement)
        setStartingSelection(startingSelection);

    // Restore the context range to what it previously was, while taking into account the newly replaced contents.
    auto newContextRange = rangeExpandedAroundRangeByCharacters(endingSelection(), resolvedCharacterRange.location, contextRangeCount - (resolvedCharacterRange.location + resolvedCharacterRange.length));
    if (!newContextRange) {
        ASSERT_NOT_REACHED();
        return;
    }

    m_currentContextRange = *newContextRange;

    if (state == State::Complete) {
        // When the command is signaled to be "complete", this commits the entire command as a whole to the undo/redo stack.
        commit();
    }
}

void WritingToolsCompositionCommand::commit()
{
    this->apply();
    m_endingContextRange = m_currentContextRange;
}

} // namespace WebCore
