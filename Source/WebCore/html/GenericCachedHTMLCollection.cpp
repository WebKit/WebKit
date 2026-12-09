/*
 * Copyright (C) 2015-2025 Apple Inc. All rights reserved.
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

#include "config.h"
#include "GenericCachedHTMLCollection.h"

#include "CachedHTMLCollectionInlines.h"
#include "HTMLNames.h"
#include "HTMLOptionElement.h"
#include "JSHTMLCollection.h"

namespace WebCore {

using namespace HTMLNames;

template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::NodeChildren>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::NodeChildren>, JSHTMLCollection>("GenericCachedHTMLCollection<NodeChildren>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::TRCells>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::TRCells>, JSHTMLCollection>("GenericCachedHTMLCollection<TRCells>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::TSectionRows>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::TSectionRows>, JSHTMLCollection>("GenericCachedHTMLCollection<TSectionRows>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::TableTBodies>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::TableTBodies>, JSHTMLCollection>("GenericCachedHTMLCollection<TableTBodies>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::SelectedOptions>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::SelectedOptions>, JSHTMLCollection>("GenericCachedHTMLCollection<SelectedOptions>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::MapAreas>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::MapAreas>, JSHTMLCollection>("GenericCachedHTMLCollection<MapAreas>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::DocImages>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::DocImages>, JSHTMLCollection>("GenericCachedHTMLCollection<DocImages>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::DocScripts>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::DocScripts>, JSHTMLCollection>("GenericCachedHTMLCollection<DocScripts>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::DocForms>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::DocForms>, JSHTMLCollection>("GenericCachedHTMLCollection<DocForms>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::DocEmbeds>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::DocEmbeds>, JSHTMLCollection>("GenericCachedHTMLCollection<DocEmbeds>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::DocLinks>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::DocLinks>, JSHTMLCollection>("GenericCachedHTMLCollection<DocLinks>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::DocAnchors>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::DocAnchors>, JSHTMLCollection>("GenericCachedHTMLCollection<DocAnchors>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::DataListOptions>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::DataListOptions>, JSHTMLCollection>("GenericCachedHTMLCollection<DataListOptions>"_s);
template<> constinit const GCTypeInfo GenericCachedHTMLCollection<CollectionType::FieldSetElements>::s_gcTypeInfo = makeGCTypeInfo<GenericCachedHTMLCollection<CollectionType::FieldSetElements>, JSHTMLCollection>("GenericCachedHTMLCollection<FieldSetElements>"_s);

template <CollectionType type>
GenericCachedHTMLCollection<type>::GenericCachedHTMLCollection(ContainerNode& base, CollectionType collectionType)
    : CachedHTMLCollection<GenericCachedHTMLCollection<type>>(base, collectionType)
{ }
// Explicit template instantiations for each CollectionType.
template GenericCachedHTMLCollection<CollectionType::NodeChildren>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::TRCells>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::TSectionRows>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::TableTBodies>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::SelectedOptions>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::MapAreas>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::DocImages>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::DocScripts>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::DocForms>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::DocEmbeds>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::DocLinks>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::DocAnchors>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::DataListOptions>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);
template GenericCachedHTMLCollection<CollectionType::FieldSetElements>::GenericCachedHTMLCollection(ContainerNode&, CollectionType);

template <CollectionType type>
GenericCachedHTMLCollection<type>::~GenericCachedHTMLCollection() = default;
template GenericCachedHTMLCollection<CollectionType::NodeChildren>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::TRCells>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::TSectionRows>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::TableTBodies>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::SelectedOptions>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::MapAreas>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::DocImages>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::DocScripts>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::DocForms>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::DocEmbeds>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::DocLinks>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::DocAnchors>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::DataListOptions>::~GenericCachedHTMLCollection();
template GenericCachedHTMLCollection<CollectionType::FieldSetElements>::~GenericCachedHTMLCollection();

template <CollectionType type>
bool GenericCachedHTMLCollection<type>::elementMatches(Element& element) const
{
    switch (type) {
    case CollectionType::NodeChildren:
        return true;
    case CollectionType::DocImages:
        return element.hasTagName(imgTag);
    case CollectionType::DocScripts:
        return element.hasTagName(scriptTag);
    case CollectionType::DocForms:
        return element.hasTagName(formTag);
    case CollectionType::TableTBodies:
        return element.hasTagName(tbodyTag);
    case CollectionType::TRCells:
        return element.hasTagName(tdTag) || element.hasTagName(thTag);
    case CollectionType::TSectionRows:
        return element.hasTagName(trTag);
    case CollectionType::SelectedOptions: {
        auto* optionElement = dynamicDowncast<HTMLOptionElement>(element);
        if (!optionElement)
            return false;
        return optionElement->selected() && optionElement->ownerSelectElement() == &this->ownerNode();
    }
    case CollectionType::DataListOptions:
        return is<HTMLOptionElement>(element);
    case CollectionType::MapAreas:
        return element.hasTagName(areaTag);
    case CollectionType::DocEmbeds:
        return element.hasTagName(embedTag);
    case CollectionType::DocLinks:
        return (element.hasTagName(aTag) || element.hasTagName(areaTag)) && element.hasAttributeWithoutSynchronization(hrefAttr);
    case CollectionType::DocAnchors:
        return element.hasTagName(aTag) && element.hasAttributeWithoutSynchronization(nameAttr);
    case CollectionType::FieldSetElements:
        return element.isFormListedElement();
    case CollectionType::ByClass:
    case CollectionType::ByTag:
    case CollectionType::ByHTMLTag:
    case CollectionType::AllDescendants:
    case CollectionType::DocAll:
    case CollectionType::DocEmpty:
    case CollectionType::DocumentAllNamedItems:
    case CollectionType::DocumentNamedItems:
    case CollectionType::FormControls:
    case CollectionType::SelectOptions:
    case CollectionType::TableRows:
    case CollectionType::WindowNamedItems:
        break;
    }
    // Remaining collection types have their own CachedHTMLCollection subclasses and are not using GenericCachedHTMLCollection.
    ASSERT_NOT_REACHED();
    return false;
}

template bool GenericCachedHTMLCollection<CollectionType::NodeChildren>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::TRCells>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::TSectionRows>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::TableTBodies>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::SelectedOptions>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::MapAreas>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::DocImages>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::DocScripts>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::DocForms>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::DocEmbeds>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::DocLinks>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::DocAnchors>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::DataListOptions>::elementMatches(Element&) const;
template bool GenericCachedHTMLCollection<CollectionType::FieldSetElements>::elementMatches(Element&) const;

} // namespace WebCore
