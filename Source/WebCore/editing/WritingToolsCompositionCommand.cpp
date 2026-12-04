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

#include "FrameSelection.h"
#include "ReplaceSelectionCommand.h"
#include "TextIterator.h"

namespace WebCore {

WritingToolsCompositionCommand::WritingToolsCompositionCommand(Ref<Document>&& document, const SimpleRange& endingContextRange)
    : CompositeEditCommand(WTF::move(document), EditAction::InsertReplacement)
    , m_endingContextRange(endingContextRange)
    , m_currentContextRange(endingContextRange)
{
}

void WritingToolsCompositionCommand::replaceContentsOfRangeWithFragment(RefPtr<DocumentFragment>&& fragment, const SimpleRange& range, MatchStyle matchStyle, State state)
{
    auto contextRange = m_currentContextRange;

    RefPtr<Node> scopeNode = contextRange.start.container->rootEditableElement();
    if (!scopeNode)
        scopeNode = document();

    auto scope = makeRangeSelectingNodeContents(*scopeNode);
    auto contextRangeInScope = characterRange(scope, contextRange);
    auto charactersOutsideContextRange = characterCount(scope) - contextRangeInScope.length;

    OptionSet<ReplaceSelectionCommand::CommandOption> options { ReplaceSelectionCommand::PreventNesting, ReplaceSelectionCommand::SanitizeFragment, ReplaceSelectionCommand::SelectReplacement };
    if (matchStyle == MatchStyle::Yes)
        options.add(ReplaceSelectionCommand::MatchStyle);

    bool isFirstReplacement = m_commands.isEmpty();
    auto startingSelection = this->startingSelection();

    applyCommandToComposite(ReplaceSelectionCommand::create(document(), WTF::move(fragment), options, EditAction::InsertReplacement), range);

    if (!isFirstReplacement)
        setStartingSelection(startingSelection);

    // The replacement only changes content inside the context range, so the text before and after it is unchanged.
    auto newScope = makeRangeSelectingNodeContents(*scopeNode);
    auto newScopeCount = characterCount(newScope);
    auto newContextRangeLength = newScopeCount > charactersOutsideContextRange ? newScopeCount - charactersOutsideContextRange : 0;
    m_currentContextRange = resolveCharacterRange(newScope, { contextRangeInScope.location, newContextRangeLength });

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
