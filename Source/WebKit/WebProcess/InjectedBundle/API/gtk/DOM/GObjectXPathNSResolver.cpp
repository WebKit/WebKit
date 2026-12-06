/*
 *  Copyright (C) 2014 Igalia S.L.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "config.h"
#include "GObjectXPathNSResolver.h"

#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

G_GNUC_BEGIN_IGNORE_DEPRECATIONS;

namespace WebKit {

GObjectXPathNSResolver::~GObjectXPathNSResolver() = default;

RefPtr<AtomStringImpl> GObjectXPathNSResolver::lookupNamespaceURI(AtomStringImpl* prefix)
{
    return AtomStringImpl::fromUTF8(webkit_dom_xpath_ns_resolver_lookup_namespace_uri(m_resolver.get(), makeUTF8CString(prefix).legacyCStringPointer()));
}

} // namespace WebKit
G_GNUC_END_IGNORE_DEPRECATIONS;
