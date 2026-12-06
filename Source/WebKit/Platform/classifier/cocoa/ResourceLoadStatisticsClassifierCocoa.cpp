/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "ResourceLoadStatisticsClassifierCocoa.h"

#if HAVE(CORE_PREDICTION)

#include "Logging.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/darwin/WeakLinking.h>

WTF_WEAK_LINK_FORCE_IMPORT(svm_load_model);

namespace WebKit {

bool ResourceLoadStatisticsClassifierCocoa::classify(unsigned subresourceUnderTopFrameDomainsCount, unsigned subresourceUniqueRedirectsToCount, unsigned subframeUnderTopFrameOriginsCount)
{
    if (!canUseCorePrediction())
        return classifyWithVectorThreshold(subresourceUnderTopFrameDomainsCount, subresourceUniqueRedirectsToCount, subframeUnderTopFrameOriginsCount);

    const auto features = [&] {
        Vector<svm_node> features;

        if (subresourceUnderTopFrameDomainsCount)
            features.append({ 1, static_cast<double>(subresourceUnderTopFrameDomainsCount) });
        if (subresourceUniqueRedirectsToCount)
            features.append({ 2, static_cast<double>(subresourceUniqueRedirectsToCount) });
        if (subframeUnderTopFrameOriginsCount)
            features.append({ 3, static_cast<double>(subframeUnderTopFrameOriginsCount) });

        // Add termination node with index -1.
        features.append({ -1, -1 });
        return features;
    }();

    double score;
    int classification = svm_predict_values(singletonPredictionModel(), features.span().data(), &score);
    LOG(ResourceLoadStatistics, "ResourceLoadStatisticsClassifierCocoa::classify(): Classified with CorePrediction.");
    return classification < 0;
}

RefPtr<StringImpl> ResourceLoadStatisticsClassifierCocoa::storagePath()
{
    RetainPtr<CFBundleRef> webKitBundle = CFBundleGetBundleWithIdentifier(CFSTR("com.apple.WebKit"));
    RetainPtr<CFURLRef> resourceURL = adoptCF(CFBundleCopyResourcesDirectoryURL(webKitBundle.get()));
    resourceURL = adoptCF(CFURLCreateCopyAppendingPathComponent(nullptr, resourceURL.get(), CFSTR("corePrediction_model"), false));
    CFErrorRef error = nullptr;
    resourceURL = adoptCF(CFURLCreateFilePathURL(nullptr, resourceURL.get(), &error));

    if (error || !resourceURL)
        return nullptr;

    RetainPtr<CFStringRef> resourceURLString = adoptCF(CFURLCopyFileSystemPath(resourceURL.get(), kCFURLPOSIXPathStyle));
    return StringImpl::create(resourceURLString.get());
}

bool ResourceLoadStatisticsClassifierCocoa::canUseCorePrediction()
{
    if (m_haveLoadedModel)
        return true;

    if (!m_useCorePrediction)
        return false;

    if (svm_load_model) {
        m_useCorePrediction = false;
        return false;
    }

    RefPtr<StringImpl> storagePathStr = storagePath();
    if (!storagePathStr || isEmpty(storagePathStr)) {
        m_useCorePrediction = false;
        return false;
    }

    if (singletonPredictionModel()) {
        m_haveLoadedModel = true;
        return true;
    }

    m_useCorePrediction = false;
    return false;
}

const struct svm_model* ResourceLoadStatisticsClassifierCocoa::singletonPredictionModel()
{
    static std::optional<struct svm_model*> corePredictionModel = [&]() -> std::optional<struct svm_model*> {
        if (auto path = storagePath(); !isEmpty(path))
            return svm_load_model(makeUTF8CString(path).legacyCStringPointer());
        return std::nullopt;
    }();

    if (corePredictionModel && corePredictionModel.value())
        return corePredictionModel.value();

    SAFE_WTFLOGALWAYS("ResourceLoadStatisticsClassifierCocoa::singletonPredictionModel(): Couldn't load model file at path %s.", makeUTF8CString(storagePath()));
    m_useCorePrediction = false;
    return nullptr;
}
}

#endif
