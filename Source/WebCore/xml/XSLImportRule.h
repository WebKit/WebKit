/*
 * This file is part of the XSL implementation.
 *
 * Copyright (C) 2004, 2006, 2008 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#if ENABLE(XSLT)

#include "CachedResourceHandle.h"
#include "CachedStyleSheetClient.h"
#include "XSLStyleSheet.h"
#include <wtf/TZoneMalloc.h>

namespace WebCore {

class CachedXSLStyleSheet;

class XSLImportRule : public RefCounted<XSLImportRule>, private CachedStyleSheetClient {
    WTF_MAKE_TZONE_ALLOCATED(XSLImportRule);
public:
    NODELETE static Ref<XSLImportRule> create(XSLStyleSheet& parentSheet, StringImpl* href);
    virtual ~XSLImportRule();
    
    const RefPtr<StringImpl>& href() const LIFETIME_BOUND { return m_strHref; }
    XSLStyleSheet* styleSheet() const LIFETIME_BOUND { return m_styleSheet.get(); }

    XSLStyleSheet* parentStyleSheet() const { return m_parentStyleSheet.get(); }
    void setParentStyleSheet(XSLStyleSheet* styleSheet) { m_parentStyleSheet = styleSheet; }

    bool isLoading();
    void loadSheet();

    // CachedResourceClient.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }
    
private:
    XSLImportRule(XSLStyleSheet& parentSheet, StringImpl* href);

    void setXSLStyleSheet(StringImpl* href, const URL& baseURL, StringImpl* sheet) override;
    
    WeakPtr<XSLStyleSheet> m_parentStyleSheet;
    RefPtr<StringImpl> m_strHref;
    RefPtr<XSLStyleSheet> m_styleSheet;
    CachedResourceHandle<CachedXSLStyleSheet> m_cachedSheet;
    bool m_loading { false };
};

} // namespace WebCore

#endif // ENABLE(XSLT)
