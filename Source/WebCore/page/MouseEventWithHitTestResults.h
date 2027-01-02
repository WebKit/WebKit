/* 
   Copyright (C) 2000 Simon Hausmann <hausmann@kde.org>
   Copyright (C) 2006 Apple Inc. All rights reserved.

   This library is free software; you can redistribute it and/or
   modify it under the terms of the GNU Library General Public
   License as published by the Free Software Foundation; either
   version 2 of the License, or (at your option) any later version.

   This library is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
   Library General Public License for more details.

   You should have received a copy of the GNU Library General Public License
   along with this library; see the file COPYING.LIB.  If not, write to
   the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
   Boston, MA 02110-1301, USA.
*/

#pragma once

#include "HitTestResult.h"
#include "PlatformMouseEvent.h"

namespace WebCore {

class Scrollbar;

class MouseEventWithHitTestResults {
public:
    MouseEventWithHitTestResults(const PlatformMouseEvent&, const HitTestResult&);

    const PlatformMouseEvent& event() const LIFETIME_BOUND { return m_event; }
    const HitTestResult& hitTestResult() const LIFETIME_BOUND { return m_hitTestResult; }
    const DoublePoint& preciseLocalPoint() const LIFETIME_BOUND { return m_hitTestResult.preciseLocalPoint(); }
    Scrollbar* scrollbar() const LIFETIME_BOUND { return m_hitTestResult.scrollbar(); }
    NODELETE bool isOverLink() const;
    bool isOverWidget() const { return m_hitTestResult.isOverWidget(); }
    Node* targetNode() const LIFETIME_BOUND { return m_hitTestResult.targetNode(); }

private:
    PlatformMouseEvent m_event;
    HitTestResult m_hitTestResult;
};

} // namespace WebCore
