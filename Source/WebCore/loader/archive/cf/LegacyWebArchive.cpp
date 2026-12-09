/*
 * Copyright (C) 2008-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "LegacyWebArchive.h"

#include "BoundaryPointInlines.h"
#include "CSSImportRule.h"
#include "CSSSerializationContext.h"
#include "CachedResource.h"
#include "DeprecatedGlobalSettings.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "Editor.h"
#include "EditorClient.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "FrameSelection.h"
#include "FrameTree.h"
#include "GCRootedContainers.h"
#include "HTMLAttachmentElement.h"
#include "HTMLFrameElement.h"
#include "HTMLFrameOwnerElement.h"
#include "HTMLIFrameElement.h"
#include "HTMLNames.h"
#include "HTMLObjectElement.h"
#include "Image.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "Logging.h"
#include "MIMETypeRegistry.h"
#include "MemoryCache.h"
#include "SerializedAttachmentData.h"
#include "Settings.h"
#include "SharedBuffer.h"
#include "StyleSheet.h"
#include "StyleSheetList.h"
#include "markup.h"
#include <algorithm>
#include <wtf/Borrow.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/RetainPtr.h>
#include <wtf/URLHash.h>
#include <wtf/URLParser.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

static constexpr unsigned maxFileNameSizeInBytes = 255;
static constexpr char defaultFileName[] = "file";
static const CFStringRef LegacyWebArchiveMainResourceKey = CFSTR("WebMainResource");
static const CFStringRef LegacyWebArchiveSubresourcesKey = CFSTR("WebSubresources");
static const CFStringRef LegacyWebArchiveSubframeArchivesKey = CFSTR("WebSubframeArchives");
static const CFStringRef LegacyWebArchiveResourceDataKey = CFSTR("WebResourceData");
static const CFStringRef LegacyWebArchiveResourceFrameNameKey = CFSTR("WebResourceFrameName");
static const CFStringRef LegacyWebArchiveResourceMIMETypeKey = CFSTR("WebResourceMIMEType");
static const CFStringRef LegacyWebArchiveResourceURLKey = CFSTR("WebResourceURL");
static const CFStringRef LegacyWebArchiveResourceFilePathKey = CFSTR("WebResourceFilePath");
static const CFStringRef LegacyWebArchiveResourceTextEncodingNameKey = CFSTR("WebResourceTextEncodingName");
static const CFStringRef LegacyWebArchiveResourceResponseKey = CFSTR("WebResourceResponse");
static const CFStringRef LegacyWebArchiveResourceResponseVersionKey = CFSTR("WebResourceResponseVersion");

NODELETE static bool isUnreservedURICharacter(char16_t character)
{
    return isASCIIAlphanumeric(character) || character == '-' || character == '.' || character == '_' || character == '~';
}

static String getFileNameFromURIComponent(StringView input)
{
    auto decodedInput = WTF::URLParser::formURLDecode(input);
    if (!decodedInput)
        return { };

    unsigned length = WTF::length(*decodedInput);
    if (!length)
        return { };

    StringBuilder result;
    result.reserveCapacity(length);
    for (unsigned index = 0; index < length; ++index) {
        char16_t character = codeUnitAt(*decodedInput, index);
        if (isUnreservedURICharacter(character)) {
            result.append(character);
            continue;
        }
        result.append('-');
    }

    return result.toString();
}

static String htmlFileExtension()
{
    auto extension = MIMETypeRegistry::preferredExtensionForMIMEType(textHTMLContentTypeAtom());
    return extension.isEmpty() ? extension : makeString('.', extension);
}

static String subframeMainResourceFilePath(const String& subresourcesDirectoryName, FrameIdentifier frameID)
{
    return makeString(subresourcesDirectoryName, "/frame_"_s, frameID.toUInt64(), htmlFileExtension());
}

static bool hasResponseURLForSaving(LocalFrame& frame)
{
    RefPtr documentLoader = frame.loader().documentLoader();
    return documentLoader && !documentLoader->response().url().isEmpty();
}

static String generateValidFileName(const URL& url, const HashSet<String>& existingFileNames, const String& extension = { })
{
    String suffix = extension.isEmpty() ? emptyString() : makeString('.', extension);
    auto extractedFileName = getFileNameFromURIComponent(url.lastPathComponent());
    if (extractedFileName.endsWith(suffix))
        extractedFileName = extractedFileName.left(extractedFileName.length() - suffix.length());
    auto fileName = extractedFileName.isEmpty() ? String::fromLatin1(defaultFileName) : extractedFileName;

    RELEASE_ASSERT(suffix.length() < maxFileNameSizeInBytes);
    unsigned maxUniqueFileNameLength = maxFileNameSizeInBytes - suffix.length();
    String uniqueFileName;

    unsigned count = 0;
    do {
        uniqueFileName = fileName;
        if (count)
            uniqueFileName = makeString(fileName, '-', count);
        if (uniqueFileName.sizeInBytes() > maxUniqueFileNameLength)
            uniqueFileName = uniqueFileName.right(maxUniqueFileNameLength);
        uniqueFileName = makeString(uniqueFileName, suffix);
        ++count;
    } while (existingFileNames.contains(uniqueFileName));

    return uniqueFileName;
}

RetainPtr<CFDictionaryRef> LegacyWebArchive::createPropertyListRepresentation(ArchiveResource* resource, MainResourceStatus isMainResource)
{
    if (!resource) {
        // The property list representation of a null/empty WebResource has the following 3 objects stored as nil.
        // FIXME: 0 is not serializable. Presumably we need to use kCFNull here instead for compatibility.
        // FIXME: But why do we need to support a resource of 0? Who relies on that?
        RetainPtr<CFMutableDictionaryRef> propertyList = adoptCF(CFDictionaryCreateMutable(0, 3, 0, 0));
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceDataKey, 0);
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceURLKey, 0);
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceMIMETypeKey, 0);
        return propertyList;
    }

    auto propertyList = adoptCF(CFDictionaryCreateMutable(0, 6, 0, &kCFTypeDictionaryValueCallBacks));

    // Resource data can be empty, but must be represented by an empty CFDataRef
    Ref data = resource->data();

    CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceDataKey, data->makeContiguous()->createCFData().get());

    // Resource URL cannot be null
    if (auto cfURL = createCFString(resource->url().string()))
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceURLKey, cfURL.get());
    else {
        LOG(Archives, "LegacyWebArchive - NULL resource URL is invalid - returning null property list");
        return nullptr;
    }

    auto& filePath = resource->relativeFilePath();
    if (!filePath.isEmpty())
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceFilePathKey, filePath.createCFString().get());

    // FrameName should be left out if empty for subresources, but always included for main resources
    auto& frameName = resource->frameName();
    if (!frameName.isEmpty() || isMainResource)
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceFrameNameKey, frameName.createCFString().get());

    // Set MIMEType, TextEncodingName, and ResourceResponse only if they actually exist
    auto& mimeType = resource->mimeType();
    if (!mimeType.isEmpty())
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceMIMETypeKey, mimeType.createCFString().get());

    auto& textEncoding = resource->textEncoding();
    if (!textEncoding.isEmpty())
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceTextEncodingNameKey, textEncoding.createCFString().get());

    // Don't include the resource response for the main resource
    if (!isMainResource) {
        if (auto resourceResponseData = createPropertyListRepresentation(resource->response()))
            CFDictionarySetValue(propertyList.get(), LegacyWebArchiveResourceResponseKey, resourceResponseData.get());
    }

    return propertyList;
}

RetainPtr<CFDictionaryRef> LegacyWebArchive::createPropertyListRepresentation(Archive& archive)
{
    auto propertyList = adoptCF(CFDictionaryCreateMutable(0, 3, 0, &kCFTypeDictionaryValueCallBacks));

    auto mainResourceDict = createPropertyListRepresentation(protect(archive.mainResource()), MainResource);
    ASSERT(mainResourceDict);
    if (!mainResourceDict)
        return nullptr;
    CFDictionarySetValue(propertyList.get(), LegacyWebArchiveMainResourceKey, mainResourceDict.get());

    auto subresourcesArray = adoptCF(CFArrayCreateMutable(0, archive.subresources().size(), &kCFTypeArrayCallBacks));
    for (Ref resource : archive.subresources()) {
        if (auto subresource = createPropertyListRepresentation(resource.ptr(), Subresource))
            CFArrayAppendValue(subresourcesArray.get(), subresource.get());
        else
            LOG(Archives, "LegacyWebArchive - Failed to create property list for subresource");
    }
    if (CFArrayGetCount(subresourcesArray.get()))
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveSubresourcesKey, subresourcesArray.get());

    auto subframesArray = adoptCF(CFArrayCreateMutable(0, archive.subframeArchives().size(), &kCFTypeArrayCallBacks));
    for (Ref subframe : archive.subframeArchives()) {
        if (auto subframeArchive = createPropertyListRepresentation(subframe.get()))
            CFArrayAppendValue(subframesArray.get(), subframeArchive.get());
        else
            LOG(Archives, "LegacyWebArchive - Failed to create property list for subframe archive");
    }
    if (CFArrayGetCount(subframesArray.get()))
        CFDictionarySetValue(propertyList.get(), LegacyWebArchiveSubframeArchivesKey, subframesArray.get());

    return propertyList;
}

ResourceResponse LegacyWebArchive::createResourceResponseFromPropertyListData(CFDataRef data, CFStringRef responseDataType)
{
    ASSERT(data);
    if (!data)
        return ResourceResponse();

    // If the ResourceResponseVersion (passed in as responseDataType) exists at all, this is a "new" web archive that we
    // can parse well in a cross platform manner If it doesn't exist, we will assume this is an "old" web archive with,
    // NSURLResponse objects in it and parse the ResourceResponse as such.
    if (!responseDataType)
        return createResourceResponseFromMacArchivedData(data);

    // FIXME: Parse the "new" format that the above comment references here. This format doesn't exist yet.
    return ResourceResponse();
}

RefPtr<ArchiveResource> LegacyWebArchive::createResource(CFDictionaryRef dictionary)
{
    ASSERT(dictionary);
    if (!dictionary)
        return nullptr;

    RetainPtr resourceData = static_cast<CFDataRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceDataKey));
    if (resourceData && CFGetTypeID(resourceData.get()) != CFDataGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - Resource data is not of type CFData, cannot create invalid resource");
        return nullptr;
    }

    RetainPtr frameName = static_cast<CFStringRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceFrameNameKey));
    if (frameName && CFGetTypeID(frameName.get()) != CFStringGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - Frame name is not of type CFString, cannot create invalid resource");
        return nullptr;
    }

    RetainPtr mimeType = static_cast<CFStringRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceMIMETypeKey));
    if (mimeType && CFGetTypeID(mimeType.get()) != CFStringGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - MIME type is not of type CFString, cannot create invalid resource");
        return nullptr;
    }

    RetainPtr url = static_cast<CFStringRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceURLKey));
    if (url && CFGetTypeID(url.get()) != CFStringGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - URL is not of type CFString, cannot create invalid resource");
        return nullptr;
    }

    RetainPtr textEncoding = static_cast<CFStringRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceTextEncodingNameKey));
    if (textEncoding && CFGetTypeID(textEncoding.get()) != CFStringGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - Text encoding is not of type CFString, cannot create invalid resource");
        return nullptr;
    }

    ResourceResponse response;

    if (RetainPtr resourceResponseData = static_cast<CFDataRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceResponseKey))) {
        if (CFGetTypeID(resourceResponseData.get()) != CFDataGetTypeID()) {
            LOG(Archives, "LegacyWebArchive - Resource response data is not of type CFData, cannot create invalid resource");
            return nullptr;
        }

        RetainPtr resourceResponseVersion = static_cast<CFStringRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceResponseVersionKey));
        if (resourceResponseVersion && CFGetTypeID(resourceResponseVersion.get()) != CFStringGetTypeID()) {
            LOG(Archives, "LegacyWebArchive - Resource response version is not of type CFString, cannot create invalid resource");
            return nullptr;
        }

        response = createResourceResponseFromPropertyListData(resourceResponseData.get(), resourceResponseVersion.get());
    }

    auto filePathValue = CFDictionaryGetValue(dictionary, LegacyWebArchiveResourceFilePathKey);
    RetainPtr filePath = dynamic_cf_cast<CFStringRef>(filePathValue);
    if (filePathValue && !filePath) {
        LOG(Archives, "LegacyWebArchive - File path is not of type CFString, cannot create invalid resource");
        return nullptr;
    }

    return ArchiveResource::create(SharedBuffer::create(resourceData.get()), URL { StringImpl::create(url.get()) }, mimeType.get(), textEncoding.get(), frameName.get(), response, filePath.get());
}

LegacyWebArchive::LegacyWebArchive(std::optional<FrameIdentifier> frameIdentifier, Vector<FrameIdentifier>&& subframeIdentifiers)
    : m_frameIdentifier(frameIdentifier)
    , m_subframeIdentifiers(WTF::move(subframeIdentifiers))
{
}

Ref<LegacyWebArchive> LegacyWebArchive::create(Ref<ArchiveResource>&& mainResource, Vector<Ref<ArchiveResource>>&& subresources, Vector<FrameIdentifier>&& subframeIdentifiers, std::optional<FrameIdentifier> mainFrameIdentifier)
{
    auto archive = adoptRef(*new LegacyWebArchive(mainFrameIdentifier, WTF::move(subframeIdentifiers)));
    archive->setMainResource(WTF::move(mainResource));

    for (auto& subresource : borrow(subresources))
        archive->addSubresource(WTF::move(subresource));

    return archive;
}

Ref<LegacyWebArchive> LegacyWebArchive::create(Ref<ArchiveResource>&& mainResource, Vector<Ref<ArchiveResource>>&& subresources, Vector<Ref<LegacyWebArchive>>&& subframeArchives, std::optional<FrameIdentifier> mainFrameIdentifier)
{
    auto archive = adoptRef(*new LegacyWebArchive(mainFrameIdentifier, { }));
    archive->setMainResource(WTF::move(mainResource));

    for (auto& subresource : borrow(subresources))
        archive->addSubresource(WTF::move(subresource));

    for (auto& subframeArchive : borrow(subframeArchives))
        archive->addSubframeArchive(WTF::move(subframeArchive));

    return archive;
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(FragmentedSharedBuffer& data)
{
    return create(URL(), data);
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(const URL&, FragmentedSharedBuffer& data)
{
    LOG(Archives, "LegacyWebArchive - Creating from raw data");

    RetainPtr<CFDataRef> cfData = data.makeContiguous()->createCFData();
    if (!cfData)
        return nullptr;

    CFErrorRef error = nullptr;

    RetainPtr<CFDictionaryRef> plist = adoptCF(static_cast<CFDictionaryRef>(CFPropertyListCreateWithData(0, cfData.get(), kCFPropertyListImmutable, 0, &error)));
    if (!plist) {
#if !LOG_DISABLED
        RetainPtr<CFStringRef> errorString = error ? adoptCF(CFErrorCopyDescription(error)) : 0;
        const char* cError = errorString ? CFStringGetCStringPtr(errorString.get(), kCFStringEncodingUTF8) : "unknown error";
        LOG(Archives, "LegacyWebArchive - Error parsing PropertyList from archive data - %s", cError);
#endif
        if (error)
            CFRelease(error);
        return nullptr;
    }

    if (CFGetTypeID(plist.get()) != CFDictionaryGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - Archive property list is not the expected CFDictionary, aborting invalid WebArchive");
        return nullptr;
    }

    return create(plist.get());
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(CFDictionaryRef dictionary)
{
    ASSERT(dictionary);
    if (!dictionary) {
        LOG(Archives, "LegacyWebArchive - Null root CFDictionary, aborting invalid WebArchive");
        return nullptr;
    }

    RetainPtr mainResourceDict = static_cast<CFDictionaryRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveMainResourceKey));
    if (!mainResourceDict) {
        LOG(Archives, "LegacyWebArchive - No main resource in archive, aborting invalid WebArchive");
        return nullptr;
    }
    if (CFGetTypeID(mainResourceDict.get()) != CFDictionaryGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - Main resource is not the expected CFDictionary, aborting invalid WebArchive");
        return nullptr;
    }

    RefPtr mainResource = createResource(mainResourceDict.get());
    if (!mainResource) {
        LOG(Archives, "LegacyWebArchive - Failed to parse main resource from CFDictionary or main resource does not exist, aborting invalid WebArchive");
        return nullptr;
    }

    if (mainResource->mimeType().isNull()) {
        LOG(Archives, "LegacyWebArchive - Main resource MIME type is required, but was null.");
        return nullptr;
    }

    RetainPtr subresourceArray = static_cast<CFArrayRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveSubresourcesKey));
    if (subresourceArray && CFGetTypeID(subresourceArray) != CFArrayGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - Subresources is not the expected Array, aborting invalid WebArchive");
        return nullptr;
    }

    Vector<Ref<ArchiveResource>> subresources;
    if (subresourceArray) {
        auto count = CFArrayGetCount(subresourceArray);
        for (CFIndex i = 0; i < count; ++i) {
            RetainPtr subresourceDict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(subresourceArray, i));
            if (CFGetTypeID(subresourceDict) != CFDictionaryGetTypeID()) {
                LOG(Archives, "LegacyWebArchive - Subresource is not expected CFDictionary, aborting invalid WebArchive");
                return nullptr;
            }

            if (auto subresource = createResource(subresourceDict))
                subresources.append(subresource.releaseNonNull());
        }
    }

    RetainPtr subframeArray = static_cast<CFArrayRef>(CFDictionaryGetValue(dictionary, LegacyWebArchiveSubframeArchivesKey));
    if (subframeArray && CFGetTypeID(subframeArray) != CFArrayGetTypeID()) {
        LOG(Archives, "LegacyWebArchive - Subframe archives is not the expected Array, aborting invalid WebArchive");
        return nullptr;
    }

    Vector<Ref<LegacyWebArchive>> subframeArchives;
    if (subframeArray) {
        auto count = CFArrayGetCount(subframeArray);
        for (CFIndex i = 0; i < count; ++i) {
            RetainPtr subframeDict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(subframeArray, i));
            if (CFGetTypeID(subframeDict) != CFDictionaryGetTypeID()) {
                LOG(Archives, "LegacyWebArchive - Subframe array is not expected CFDictionary, aborting invalid WebArchive");
                return nullptr;
            }

            if (RefPtr subFrameArchive = create(subframeDict))
                subframeArchives.append(subFrameArchive.releaseNonNull());
        }
    }

    return create(mainResource.releaseNonNull(), WTF::move(subresources), WTF::move(subframeArchives), std::nullopt);
}

RetainPtr<CFDataRef> LegacyWebArchive::rawDataRepresentation()
{
    auto propertyList = createPropertyListRepresentation(*this);
    ASSERT(propertyList);
    if (!propertyList) {
        LOG(Archives, "LegacyWebArchive - Failed to create property list for archive, returning no data");
        return nullptr;
    }

    auto stream = adoptCF(CFWriteStreamCreateWithAllocatedBuffers(0, 0));

    CFWriteStreamOpen(stream.get());
    CFPropertyListWrite(propertyList.get(), stream.get(), kCFPropertyListBinaryFormat_v1_0, 0, 0);

    auto plistData = adoptCF(static_cast<CFDataRef>(CFWriteStreamCopyProperty(stream.get(), kCFStreamPropertyDataWritten)));
    ASSERT(plistData);

    CFWriteStreamClose(stream.get());

    if (!plistData) {
        LOG(Archives, "LegacyWebArchive - Failed to convert property list into raw data, returning no data");
        return nullptr;
    }

    return plistData;
}

#if !PLATFORM(COCOA)

ResourceResponse LegacyWebArchive::createResourceResponseFromMacArchivedData(CFDataRef responseData)
{
    // FIXME: If is is possible to parse in a serialized NSURLResponse manually, without using
    // NSKeyedUnarchiver, manipulating plists directly, then we want to do that here.
    // Until then, this can be done on Mac only.
    return ResourceResponse();
}

RetainPtr<CFDataRef> LegacyWebArchive::createPropertyListRepresentation(const ResourceResponse& response)
{
    // FIXME: Write out the "new" format described in createResourceResponseFromPropertyListData once we invent it.
    return nullptr;
}

#endif

RefPtr<LegacyWebArchive> LegacyWebArchive::create(Node& node)
{
    return create(node, { });
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(Node& node, ArchiveOptions&& options, NOESCAPE const Function<bool(LocalFrame&)>& frameFilter)
{
    RefPtr frame = node.document().frame();
    if (!frame)
        return nullptr;

    auto currentOptions = WTF::move(options);
    // If the page was loaded with JavaScript enabled, we don't want to archive <noscript> tags
    // In practice we don't actually know whether scripting was enabled when the page was originally loaded
    // but we can approximate that by checking if scripting is enabled right now.
    if (frame->page() && frame->page()->settings().isScriptEnabled())
        currentOptions.markupExclusionRules.append(MarkupExclusionRule { AtomString { "noscript"_s }, { } });

    // This archive is created for saving, and all subresources URLs will be rewritten to relative file paths
    // based on the main resource file.
    if (!currentOptions.mainResourceFileName.isEmpty())
        currentOptions.markupExclusionRules.append(MarkupExclusionRule { AtomString { "base"_s }, { } });

    return createInternal(node, currentOptions, frameFilter);
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(LocalFrame& frame)
{
    return create(frame, { });
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(LocalFrame& frame, ArchiveOptions&& options)
{
    RefPtr documentLoader = frame.loader().documentLoader();
    if (!documentLoader)
        return nullptr;

    auto mainResource = documentLoader->mainResource();
    if (!mainResource)
        return nullptr;

    Vector<Ref<LegacyWebArchive>> subframeArchives;
    Vector<FrameIdentifier> subframeIdentifiers;
    for (RefPtr child = frame.tree().firstChild(); child; child = child->tree().nextSibling()) {
        if (options.shouldArchiveSubframes == ShouldArchiveSubframes::No) {
            subframeIdentifiers.append(child->frameID());
            continue;
        }

        if (RefPtr localChild = dynamicDowncast<LocalFrame>(child)) {
            if (auto childFrameArchive = create(*localChild, { }))
                subframeArchives.append(childFrameArchive.releaseNonNull());
        }
    }

    if (!subframeIdentifiers.isEmpty()) {
        ASSERT(subframeArchives.isEmpty());
        return create(mainResource.releaseNonNull(), documentLoader->subresources(), WTF::move(subframeIdentifiers), frame.frameID());
    }

    return create(mainResource.releaseNonNull(), documentLoader->subresources(), WTF::move(subframeArchives), frame.frameID());
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(const SimpleRange& range)
{
    return LegacyWebArchive::create(range, { });
}

RefPtr<LegacyWebArchive> LegacyWebArchive::create(const SimpleRange& range, ArchiveOptions&& options)
{
    auto& document = range.start.document();
    RefPtr frame = document.frame();
    if (!frame)
        return nullptr;

    // FIXME: This is always "for interchange". Is that right?
    Vector<GCPersistent<Node>> nodeList;
    auto markupString = makeString(documentTypeString(document), serializePreservingVisualAppearance(range, &nodeList, AnnotateForInterchange::Yes));
    GCRootedVector<Node*> nodes;
    nodes.reserveInitialCapacity(nodeList.size());
    for (size_t i = 0; i < nodeList.size(); ++i)
        nodes.append(nodeList[i].get());
    return createInternal(markupString, WTF::move(options), *frame, nodes.span(), nullptr);
}

#if ENABLE(ATTACHMENT_ELEMENT)

static void addSubresourcesForAttachmentElementsIfNecessary(LocalFrame& frame, std::span<Node* const> nodes, Vector<Ref<ArchiveResource>>& subresources)
{
    if (!DeprecatedGlobalSettings::attachmentElementEnabled())
        return;

    Vector<String> identifiers;
    for (auto* node : nodes) {
        auto* attachment = dynamicDowncast<HTMLAttachmentElement>(node);
        if (!attachment)
            continue;

        auto uniqueIdentifier = attachment->uniqueIdentifier();
        if (uniqueIdentifier.isEmpty())
            continue;

        identifiers.append(WTF::move(uniqueIdentifier));
    }

    if (identifiers.isEmpty())
        return;

    CheckedPtr editorClient = frame.editor().client();
    if (!editorClient)
        return;

    auto frameName = frame.tree().uniqueName();
    for (auto& data : editorClient->serializedAttachmentDataForIdentifiers(WTF::move(identifiers))) {
        auto resourceURL = HTMLAttachmentElement::archiveResourceURL(data.identifier);
        if (auto resource = ArchiveResource::create(data.data.ptr(), WTF::move(resourceURL), data.mimeType, { }, frameName))
            subresources.append(resource.releaseNonNull());
    }
}

#endif

static HashMap<Ref<CSSStyleSheet>, String> addSubresourcesForCSSStyleSheetsIfNecessary(LocalFrame& frame, const String& subresourcesDirectoryName, HashSet<String>& uniqueFileNames, HashMap<String, String>& uniqueSubresources, Vector<Ref<ArchiveResource>>& subresources)
{
    if (subresourcesDirectoryName.isEmpty())
        return { };

    auto* document = frame.document();
    if (!document)
        return { };

    CSS::SerializationContext serializationContext;

    HashMap<Ref<CSSStyleSheet>, String> uniqueCSSStyleSheets;
    auto& documentStyleSheets = document->styleSheets();
    for (unsigned index = 0; index < documentStyleSheets.length(); ++index) {
        RefPtr cssStyleSheet = dynamicDowncast<CSSStyleSheet>(documentStyleSheets.item(index));
        if (!cssStyleSheet)
            continue;

        if (uniqueCSSStyleSheets.contains(*cssStyleSheet))
            continue;

        HashSet<Ref<CSSStyleSheet>> cssStyleSheets;
        cssStyleSheets.add(*cssStyleSheet);
        cssStyleSheet->getChildStyleSheets(cssStyleSheets);
        for (auto& currentCSSStyleSheet : cssStyleSheets) {
            bool isExternalStyleSheet = !currentCSSStyleSheet->href().isEmpty() || currentCSSStyleSheet->ownerRule();
            if (!isExternalStyleSheet)
                continue;

            auto url = currentCSSStyleSheet->baseURL();
            if (url.isNull() || url.isEmpty())
                continue;

            uniqueCSSStyleSheets.ensure(currentCSSStyleSheet.copyRef(), [&] {
                // Delete cached resource for this style sheet.
                auto index = subresources.findIf([&](auto& subresource) {
                    return subresource->url() == url;
                });
                if (index != notFound) {
                    String fileName = FileSystem::lastComponentOfPathIgnoringTrailingSlash(borrow(subresources)[index]->relativeFilePath().impl());
                    uniqueFileNames.remove(fileName);
                    uniqueSubresources.remove(url.string());
                    subresources.removeAt(index);
                }

                auto extension = MIMETypeRegistry::preferredExtensionForMIMEType(cssContentTypeAtom());
                String subresourceFileName = generateValidFileName(url, uniqueFileNames, extension);
                uniqueFileNames.add(subresourceFileName);
                auto path = FileSystem::pathByAppendingComponent(subresourcesDirectoryName, subresourceFileName);
                serializationContext.replacementURLStringsForCSSStyleSheet.add(currentCSSStyleSheet.copyRef(), WTF::move(subresourceFileName));
                return path;
            });
        }
    }

    auto frameName = frame.tree().uniqueName();
    for (auto& [urlString, path] : borrow(uniqueSubresources)) {
        // The style sheet files are stored in the same directory as other subresources.
        serializationContext.replacementURLStrings.add(urlString, FileSystem::lastComponentOfPathIgnoringTrailingSlash(path.impl()));
    }

    for (auto& [cssStyleSheet, path]  : borrow(uniqueCSSStyleSheets)) {
        auto contentString = protect(cssStyleSheet)->cssText(serializationContext);
        if (auto newResource = ArchiveResource::create(utf8Buffer(contentString), URL { cssStyleSheet->href().releaseImpl() }, "text/css"_s, "UTF-8"_s, frameName, ResourceResponse(), path))
            subresources.append(newResource.releaseNonNull());
    }

    return frame.isMainFrame() ? uniqueCSSStyleSheets : serializationContext.replacementURLStringsForCSSStyleSheet;
}

RefPtr<LegacyWebArchive> LegacyWebArchive::createInternal(Node& node, const ArchiveOptions& options, NOESCAPE const Function<bool(LocalFrame&)>& frameFilter)
{
    RefPtr frame = node.document().frame();
    if (!frame)
        return nullptr;

    Vector<GCPersistent<Node>> nodeList;
    String markupString = serializeFragment(node, SerializedNodes::SubtreeIncludingNode, &nodeList, ResolveURLs::NoExcludingURLsForPrivacy, std::nullopt, SerializeShadowRoots::AllForInterchange, { }, options.markupExclusionRules);
    auto nodeType = node.nodeType();
    if (nodeType != NodeType::Document && nodeType != NodeType::DocumentType)
        markupString = makeString(documentTypeString(node.document()), markupString);

    GCRootedVector<Node*> nodes;
    nodes.reserveInitialCapacity(nodeList.size());
    for (size_t i = 0; i < nodeList.size(); ++i)
        nodes.append(nodeList[i].get());
    return createInternal(markupString, options, *frame, nodes.span(), frameFilter);
}

RefPtr<LegacyWebArchive> LegacyWebArchive::createInternal(const String& markupString, const ArchiveOptions& options, LocalFrame& frame, std::span<Node* const> nodes, NOESCAPE const Function<bool(LocalFrame&)>& frameFilter)
{
    auto& response = frame.loader().documentLoader()->response();
    URL responseURL = response.url();

    // it's possible to have a response without a URL here
    // <rdar://problem/5454935>
    if (responseURL.isNull())
        responseURL = URL({ }, emptyString().impl());

    auto mainResource = ArchiveResource::create(utf8Buffer(markupString), responseURL, response.mimeType(), "UTF-8"_s, frame.tree().uniqueName());
    if (!mainResource)
        return nullptr;

    Vector<Ref<LegacyWebArchive>> subframeArchives;
    Vector<FrameIdentifier> subframeIdentifiers;
    Vector<Ref<ArchiveResource>> subresources;
    HashMap<String, String> uniqueSubresources;
    HashSet<String> uniqueFileNames;
    String subresourcesDirectoryName = options.mainResourceFileName.isNull() ? String { } : makeString(options.mainResourceFileName, "_files"_s);

    for (auto* node : nodes) {
        auto* frameOwnerElement = dynamicDowncast<HTMLFrameOwnerElement>(node);
        RefPtr childFrame = frameOwnerElement ? frameOwnerElement->contentFrame() : nullptr;
        RefPtr localChildFrame = dynamicDowncast<LocalFrame>(childFrame.get());
        if (childFrame) {
            if (frameFilter && localChildFrame && !frameFilter(*localChildFrame))
                continue;

            if (options.shouldArchiveSubframes == ShouldArchiveSubframes::No) {
                if (!subresourcesDirectoryName.isNull() && (!localChildFrame || hasResponseURLForSaving(*localChildFrame))) {
                    auto subframeMainResourceRelativePath = subframeMainResourceFilePath(subresourcesDirectoryName, childFrame->frameID());
                    uniqueSubresources.add(makeString(childFrame->frameID().toUInt64()), frame.isMainFrame() ? subframeMainResourceRelativePath : FileSystem::lastComponentOfPathIgnoringTrailingSlash(subframeMainResourceRelativePath.impl()));
                }
                subframeIdentifiers.append(childFrame->frameID());
                continue;
            }

            if (!localChildFrame)
                continue;

            if (auto subframeArchive = createInternal(*localChildFrame->document(), options, frameFilter)) {
                RefPtr subframeMainResource = subframeArchive->mainResource();
                auto subframeMainResourceURL = subframeMainResource ? subframeMainResource->url() : URL { };
                if (!subframeMainResourceURL.isEmpty()) {
                    auto subframeMainResourceRelativePath = frame.isMainFrame() ? subframeMainResource->relativeFilePath() : FileSystem::lastComponentOfPathIgnoringTrailingSlash(subframeMainResource->relativeFilePath().impl());
                    uniqueSubresources.add(makeString(childFrame->frameID().toUInt64()), subframeMainResourceRelativePath);
                }
                subframeArchives.append(subframeArchive.releaseNonNull());
            } else
                LOG_ERROR("Unabled to archive subframe %s", childFrame->tree().uniqueName());

        } else {
            OrderedHashSet<URL> subresourceURLs;
            node->getSubresourceURLs(subresourceURLs);
            node->getCandidateSubresourceURLs(subresourceURLs);

            if (options.shouldSaveScriptsFromMemoryCache == ShouldSaveScriptsFromMemoryCache::Yes && responseURL.protocolIsInHTTPFamily()) {
                RegistrableDomain domain { responseURL };
                MemoryCache::singleton().forEachSessionResource(frame.page()->sessionID(), [&](auto& resource) {
                    if (domain.matches(resource.url()) && resource.hasClients() && (resource.type() == CachedResource::Type::Script || resource.type() == CachedResource::Type::JSON || resource.type() == CachedResource::Type::Text))
                        subresourceURLs.add(resource.url());
                });
            }

            ASSERT(frame.loader().documentLoader());
            Ref documentLoader = *frame.loader().documentLoader();

            for (auto& subresourceURL : subresourceURLs) {
                // WebArchive is created for saving, and we don't need to store resources for data URLs.
                if (!subresourcesDirectoryName.isNull() && subresourceURL.protocolIsData())
                    continue;

                uniqueSubresources.ensure(subresourceURL.string(), [&] -> String {
                    auto resource = documentLoader->subresource(subresourceURL);
                    if (!resource) {
                        ResourceRequest request(URL { subresourceURL });
                        if (auto* document = frame.document()) {
                            request.setShouldBlockThirdPartyStorage(document->shouldBlockThirdPartyStorage());
                            request.setFirstPartyForCookies(document->firstPartyForCookies());
                        }
                        if (RefPtr cachedResource = MemoryCache::singleton().resourceForRequest(request, frame.page()->sessionID()))
                            resource = ArchiveResource::create(cachedResource->resourceBuffer(), subresourceURL, cachedResource->response());
                    }

                    if (!resource) {
                        // FIXME: should do something better than spew to console here
                        LOG_ERROR("Failed to archive subresource for %s", subresourceURL);
                        return emptyString();
                    }

                    String uniqueSubresourcePath = emptyString();
                    if (!subresourcesDirectoryName.isNull()) {
                        String subresourceFileName = generateValidFileName(subresourceURL, uniqueFileNames);
                        uniqueFileNames.add(subresourceFileName);
                        String subresourceFilePath = FileSystem::pathByAppendingComponent(subresourcesDirectoryName, subresourceFileName);
                        resource->setRelativeFilePath(subresourceFilePath);
                        uniqueSubresourcePath = frame.isMainFrame() ? subresourceFilePath : subresourceFileName;
                    }

                    subresources.append(resource.releaseNonNull());
                    return uniqueSubresourcePath;
                });
            }
        }
    }

    auto uniqueCSSStyleSheets = addSubresourcesForCSSStyleSheetsIfNecessary(frame, subresourcesDirectoryName, uniqueFileNames, uniqueSubresources, subresources);

#if ENABLE(ATTACHMENT_ELEMENT)
    addSubresourcesForAttachmentElementsIfNecessary(frame, nodes, subresources);
#endif

    // If we are archiving the entire page, add any link icons that we have data for.
    if (!nodes.empty() && nodes[0]->isDocumentNode()) {
        RefPtr documentLoader = frame.loader().documentLoader();
        ASSERT(documentLoader);
        for (auto& icon : documentLoader->linkIcons()) {
            if (uniqueSubresources.contains(icon.url.string()))
                continue;

            auto resource = documentLoader->subresource(icon.url);
            if (!resource)
                continue;

            String uniqueSubresourcePath = emptyString();
            if (!subresourcesDirectoryName.isNull()) {
                String subresourceFileName = generateValidFileName(icon.url, uniqueFileNames);
                uniqueFileNames.add(subresourceFileName);
                String subresourceFilePath = FileSystem::pathByAppendingComponent(subresourcesDirectoryName, subresourceFileName);
                resource->setRelativeFilePath(subresourceFilePath);
                uniqueSubresourcePath = frame.isMainFrame() ? subresourceFilePath : subresourceFileName;
            }
            uniqueSubresources.add(icon.url.string(), WTF::move(uniqueSubresourcePath));

            subresources.append(resource.releaseNonNull());
        }
    }

    if (!options.mainResourceFileName.isNull()) {
        auto* document = frame.document();
        if (!document)
            return nullptr;

        if (!hasResponseURLForSaving(frame))
            return nullptr;

        auto extension = htmlFileExtension();
        auto mainFrameFileNameWithExtension = options.mainResourceFileName.endsWith(extension) ? options.mainResourceFileName : makeString(options.mainResourceFileName, extension);
        auto fileNameWithExtension = frame.isMainFrame() ? mainFrameFileNameWithExtension : subframeMainResourceFilePath(subresourcesDirectoryName, frame.frameID());

        ResolveURLs resolveURLs = ResolveURLs::NoExcludingURLsForPrivacy;
        // Base element is excluded, so all URLs should be replaced with absolute URL.
        bool baseElementExcluded = std::ranges::any_of(options.markupExclusionRules, [&](auto& rule) {
            return rule.elementLocalName == "base"_s;
        });
        if (!document->baseElementURL().isEmpty() && baseElementExcluded)
            resolveURLs = ResolveURLs::YesExcludingURLsForPrivacy;

        String updatedMarkupString = serializeFragmentWithURLReplacement(*document, SerializedNodes::SubtreeIncludingNode, nullptr, resolveURLs, std::nullopt, WTF::move(uniqueSubresources), WTF::move(uniqueCSSStyleSheets), SerializeShadowRoots::AllForInterchange, { }, options.markupExclusionRules);
        mainResource = ArchiveResource::create(utf8Buffer(updatedMarkupString), responseURL, response.mimeType(), "UTF-8"_s, frame.tree().uniqueName(), ResourceResponse(), fileNameWithExtension);
    }

    if (!subframeIdentifiers.isEmpty()) {
        ASSERT(subframeArchives.isEmpty());
        return create(mainResource.releaseNonNull(), WTF::move(subresources), WTF::move(subframeIdentifiers), frame.frameID());
    }

    return create(mainResource.releaseNonNull(), WTF::move(subresources), WTF::move(subframeArchives), frame.frameID());
}

RefPtr<LegacyWebArchive> LegacyWebArchive::createFromSelection(LocalFrame* frame)
{
    return createFromSelection(frame, { });
}

RefPtr<LegacyWebArchive> LegacyWebArchive::createFromSelection(LocalFrame* frame, ArchiveOptions&& options)
{
    if (!frame)
        return nullptr;

    auto* document = frame->document();
    if (!document)
        return nullptr;

    StringBuilder builder;
    builder.append(documentTypeString(*document));

    Vector<GCPersistent<Node>> nodeList;
    builder.append(serializePreservingVisualAppearance(frame->selection().selection(), ResolveURLs::NoExcludingURLsForPrivacy, SerializeComposedTree::Yes, IgnoreUserSelectNone::Yes, PreserveBaseElement::Yes, PreserveDirectionForInlineText::Yes, &nodeList));

    GCRootedVector<Node*> nodes;
    nodes.reserveInitialCapacity(nodeList.size());
    for (size_t i = 0; i < nodeList.size(); ++i)
        nodes.append(nodeList[i].get());
    RefPtr archive = createInternal(builder.toString(), WTF::move(options), *frame, nodes.span(), { });
    if (!archive)
        return nullptr;

    if (!document->isFrameSet())
        return archive;

    // Wrap the frameset document in an iframe so it can be pasted into
    // another document (which will have a body or frameset of its own). 
    auto iframeMarkup = makeString("<iframe frameborder=\"no\" marginwidth=\"0\" marginheight=\"0\" width=\"98%\" height=\"98%\" src=\""_s, protect(frame->loader().documentLoader()->response().url().string()), "\"></iframe>"_s);
    auto iframeResource = ArchiveResource::create(utf8Buffer(iframeMarkup), aboutBlankURL(), textHTMLContentTypeAtom(), "UTF-8"_s, String());

    return create(iframeResource.releaseNonNull(), { }, { archive.releaseNonNull() }, frame->frameID());
}

}
