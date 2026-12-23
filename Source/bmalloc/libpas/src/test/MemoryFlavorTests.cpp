/*
 * Copyright (c) 2026 Apple Inc. All rights reserved.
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

#include "TestHarness.h"

#include "bmalloc_heap_config.h"
#include "pas_bootstrap_heap_page_provider.h"
#include "pas_heap_lock.h"
#include "pas_internal_config.h"
#include "pas_memory_flavor.h"
#include "pas_mte.h"
#include "pas_mte_config.h"
#include "pas_page_malloc.h"
#include "tagged_bmalloc_heap_config.h"
#include <vector>
#if PAS_ENABLE_JIT
#include "jit_heap_config.h"
#endif
#if PAS_OS(DARWIN)
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif

using namespace std;

namespace {

void testHeapConfigFlavors()
{
    CHECK_EQUAL(bmalloc_heap_config.memory_flavor, pas_memory_flavor_plain);
    CHECK_EQUAL(tagged_bmalloc_heap_config.memory_flavor, pas_memory_flavor_mte);
#if PAS_ENABLE_JIT
    CHECK_EQUAL(jit_heap_config.memory_flavor, pas_memory_flavor_rwx);
    CHECK(pas_memory_flavor_client_owns_permissions(jit_heap_config.memory_flavor));
    CHECK(pas_memory_flavor_is_executable(jit_heap_config.memory_flavor));
#endif
}

void testPageCachesUseHeapConfigFlavor()
{
    /* Every page cache of a heap config, including the one backing large allocations, must get its
       memory from the bootstrap page provider of the heap config's flavor. */
    CHECK(bmalloc_page_caches.large_heap_cache.provider == pas_bootstrap_heap_page_provider);
    CHECK(bmalloc_page_caches.small_exclusive_segregated_megapage_cache.provider == pas_bootstrap_heap_page_provider);
    CHECK(bmalloc_page_caches.small_other_megapage_cache.provider == pas_bootstrap_heap_page_provider);
    CHECK(bmalloc_page_caches.medium_megapage_cache.provider == pas_bootstrap_heap_page_provider);

    CHECK(tagged_bmalloc_page_caches.large_heap_cache.provider == pas_mte_bootstrap_heap_page_provider);
    CHECK(tagged_bmalloc_page_caches.small_exclusive_segregated_megapage_cache.provider == pas_mte_bootstrap_heap_page_provider);
    CHECK(tagged_bmalloc_page_caches.small_other_megapage_cache.provider == pas_mte_bootstrap_heap_page_provider);
    CHECK(tagged_bmalloc_page_caches.medium_megapage_cache.provider == pas_mte_bootstrap_heap_page_provider);

    CHECK(!PAS_BOOTSTRAP_HEAP_PAGE_PROVIDER_FOR_FLAVOR(pas_memory_flavor_rwx));
}

#if PAS_ENABLE_MTE
// Returns whether the granule at ptr has MTE tag storage, by storing a non-zero tag to it and reading
// it back: on memory without tag storage, tag loads read as zero. Leaves the granule's tag as zero.
// Must only be called when MTE is enabled, and only on memory that should have tag storage: a tag
// store to memory without it can fault.
bool hasMTETagStorage(void* ptr)
{
    static constexpr uintptr_t probeTag = 5;

    uintptr_t untagged = reinterpret_cast<uintptr_t>(ptr) & ~PAS_MTE_TAG_MASK;
    uintptr_t tagged = untagged | (probeTag << PAS_MTE_TAG_SHIFT);
    PAS_MTE_SET_TAG(tagged);

    uintptr_t loaded = untagged;
    PAS_MTE_GET_MTAG(loaded);

    PAS_MTE_SET_TAG(untagged);

    return ((loaded & PAS_MTE_TAG_MASK) >> PAS_MTE_TAG_SHIFT) == probeTag;
}
#endif

// Checks that every page of [begin, begin + size) has MTE tag storage if memory of this flavor should.
// Does not check that pages of other flavors lack it, since probing for that faults.
void assertMTETagStorage(void* begin, size_t size, pas_memory_flavor flavor)
{
#if PAS_ENABLE_MTE
    pas_mte_ensure_initialized();
    if (!PAS_USE_MTE)
        return;
    if (!pas_memory_flavor_needs_mte_tag_storage(flavor))
        return;
    for (size_t offset = 0; offset < size; offset += pas_page_malloc_alignment())
        CHECK(hasMTETagStorage(static_cast<char*>(begin) + offset));
#else
    PAS_UNUSED_PARAM(begin);
    PAS_UNUSED_PARAM(size);
    PAS_UNUSED_PARAM(flavor);
#endif
}

void testAllocateAndZeroFill(pas_memory_flavor flavor, size_t numPages)
{
    size_t size = numPages * pas_page_malloc_alignment();

    pas_aligned_allocation_result result = pas_page_malloc_try_allocate_without_deallocating_padding(
        size, pas_alignment_create_trivial(), flavor);
    CHECK(result.result);
    CHECK_EQUAL(result.result_size, size);
    CHECK_EQUAL(result.zero_mode, pas_zero_mode_is_all_zero);

    char* bytes = static_cast<char*>(result.result);
    for (size_t index = 0; index < size; ++index)
        CHECK_EQUAL(bytes[index], 0);
    assertMTETagStorage(bytes, size, flavor);

    memset(bytes, 42, size);

    pas_page_malloc_zero_fill(bytes, size, flavor);

    // Zero-filling must not change the memory's flavor; in particular, mte memory must keep its tag
    // storage.
    for (size_t index = 0; index < size; ++index)
        CHECK_EQUAL(bytes[index], 0);
    assertMTETagStorage(bytes, size, flavor);

    pas_page_malloc_deallocate(result.left_padding, result.left_padding_size + size + result.right_padding_size);
}

// The attributes a page was mapped with, as far as the OS reports them. Zero-filling or decommitting and
// recommitting memory must leave them as they were: remapping a page in place with the wrong flags would
// silently change its flavor.
struct MappingAttributes {
    int protection;
    int maxProtection;
    unsigned userTag;
};

// The attributes of each page of [begin, begin + size). Empty where the OS doesn't report them (only Darwin
// does here), in which case the checks below compare nothing.
vector<MappingAttributes> mappingAttributes(void* begin, size_t size)
{
    vector<MappingAttributes> result;
#if PAS_OS(DARWIN)
    for (size_t offset = 0; offset < size; offset += pas_page_malloc_alignment()) {
        mach_vm_address_t page = reinterpret_cast<mach_vm_address_t>(begin) + offset;
        mach_vm_address_t address = page;
        mach_vm_size_t regionSize = 0;
        natural_t depth = 0;
        vm_region_submap_info_data_64_t info;
        mach_msg_type_number_t count = VM_REGION_SUBMAP_INFO_COUNT_64;
        kern_return_t kr = mach_vm_region_recurse(
            mach_task_self(), &address, &regionSize, &depth, reinterpret_cast<vm_region_recurse_info_t>(&info), &count);
        CHECK_EQUAL(kr, KERN_SUCCESS);
        CHECK(address <= page && page < address + regionSize);
        result.push_back({ info.protection, info.max_protection, info.user_tag });
    }
#else
    PAS_UNUSED_PARAM(begin);
    PAS_UNUSED_PARAM(size);
#endif
    return result;
}

void checkMappingAttributesEqual(const vector<MappingAttributes>& expected, const vector<MappingAttributes>& actual)
{
    CHECK_EQUAL(expected.size(), actual.size());
    for (size_t index = 0; index < expected.size(); ++index) {
        CHECK_EQUAL(expected[index].protection, actual[index].protection);
        CHECK_EQUAL(expected[index].maxProtection, actual[index].maxProtection);
        CHECK_EQUAL(expected[index].userTag, actual[index].userTag);
    }
}

void checkAllZero(const char* bytes, size_t size)
{
    for (size_t index = 0; index < size; ++index)
        CHECK_EQUAL(bytes[index], 0);
}

// Zero-filling has two ways to work: zeroing in place with madvise(MADV_ZERO), and remapping the pages in
// place. libpas only tries MADV_ZERO in some processes (e.g. when MTE is enabled), so the remap is the usual
// path elsewhere; this picks the path. Each test runs in its own process, so this doesn't leak into other tests.
void setUseMadvZero(bool useMadvZero)
{
    pas_page_malloc_set_madv_zero_supported_for_testing(useMadvZero);
}

pas_aligned_allocation_result mapDirtyPages(pas_memory_flavor flavor, size_t size)
{
    pas_aligned_allocation_result result = pas_page_malloc_try_allocate_without_deallocating_padding(
        size, pas_alignment_create_trivial(), flavor);
    CHECK(result.result);
    CHECK_EQUAL(result.result_size, size);
    memset(result.result, 42, size);
    return result;
}

void unmapPages(const pas_aligned_allocation_result& result, size_t size)
{
    pas_page_malloc_deallocate(result.left_padding, result.left_padding_size + size + result.right_padding_size);
}

void testZeroFillPreservesMapping(pas_memory_flavor flavor, size_t numPages, bool useMadvZero)
{
    size_t size = numPages * pas_page_malloc_alignment();
    setUseMadvZero(useMadvZero);

    pas_aligned_allocation_result result = mapDirtyPages(flavor, size);
    char* bytes = static_cast<char*>(result.result);
    vector<MappingAttributes> original = mappingAttributes(bytes, size);

    pas_page_malloc_zero_fill(bytes, size, flavor);

    checkAllZero(bytes, size);
    checkMappingAttributesEqual(original, mappingAttributes(bytes, size));
    assertMTETagStorage(bytes, size, flavor);

    unmapPages(result, size);
}

// Decommitting with decommit_zero_fill zero-fills the pages instead of madvising them away, and (in testing
// builds, where PAS_MPROTECT_DECOMMITTED is on) protects them PROT_NONE until they're committed again. After
// recommitting, the pages must read as zero and be mapped exactly as they were originally.
void testDecommitWithZeroFillPreservesMapping(pas_memory_flavor flavor, size_t numPages, bool useMadvZero)
{
    size_t size = numPages * pas_page_malloc_alignment();
    setUseMadvZero(useMadvZero);
    bool oldDecommitZeroFill = pas_page_malloc_data_instance.decommit_zero_fill;
    pas_page_malloc_data_instance.decommit_zero_fill = true;

    pas_aligned_allocation_result result = mapDirtyPages(flavor, size);
    char* bytes = static_cast<char*>(result.result);
    vector<MappingAttributes> original = mappingAttributes(bytes, size);

    pas_page_malloc_decommit(bytes, size, flavor);

#if PAS_OS(DARWIN)
    // While decommitted, only the dynamic protection may differ from the original mapping.
    vector<MappingAttributes> decommitted = mappingAttributes(bytes, size);
    CHECK_EQUAL(decommitted.size(), original.size());
    for (size_t index = 0; index < decommitted.size(); ++index) {
        if (PAS_MPROTECT_DECOMMITTED)
            CHECK_EQUAL(decommitted[index].protection, VM_PROT_NONE);
        else
            CHECK_EQUAL(decommitted[index].protection, original[index].protection);
        CHECK_EQUAL(decommitted[index].maxProtection, original[index].maxProtection);
        CHECK_EQUAL(decommitted[index].userTag, original[index].userTag);
    }
#endif

    pas_page_malloc_commit(bytes, size, flavor);

    checkAllZero(bytes, size);
    checkMappingAttributesEqual(original, mappingAttributes(bytes, size));
    assertMTETagStorage(bytes, size, flavor);

    unmapPages(result, size);
    pas_page_malloc_data_instance.decommit_zero_fill = oldDecommitZeroFill;
}

void testBootstrapProviderFlavor(pas_heap_page_provider provider, pas_memory_flavor flavor)
{
    /* Each flavor's bootstrap page provider must hand out memory of its own flavor. The memory is
       intentionally never freed: bootstrap memory cannot be returned. */
    size_t size = pas_page_malloc_alignment();
    pas_heap_lock_lock();
    pas_allocation_result result = provider(
        size, pas_alignment_create_traditional(size), "test", nullptr, nullptr, nullptr);
    pas_heap_lock_unlock();
    CHECK(result.did_succeed);
    assertMTETagStorage(reinterpret_cast<void*>(result.begin), size, flavor);
}

} // anonymous namespace

void addMemoryFlavorTests()
{
    ADD_TEST(testHeapConfigFlavors());
    ADD_TEST(testPageCachesUseHeapConfigFlavor());
    ADD_TEST(testAllocateAndZeroFill(pas_memory_flavor_plain, 1));
    ADD_TEST(testAllocateAndZeroFill(pas_memory_flavor_plain, 16));
    ADD_TEST(testAllocateAndZeroFill(pas_memory_flavor_mte, 1));
    ADD_TEST(testAllocateAndZeroFill(pas_memory_flavor_mte, 16));
    ADD_TEST(testAllocateAndZeroFill(pas_memory_flavor_protected, 1));
    ADD_TEST(testAllocateAndZeroFill(pas_memory_flavor_protected, 16));
    ADD_TEST(testZeroFillPreservesMapping(pas_memory_flavor_plain, 4, true));
    ADD_TEST(testZeroFillPreservesMapping(pas_memory_flavor_plain, 4, false));
    ADD_TEST(testZeroFillPreservesMapping(pas_memory_flavor_mte, 4, true));
    ADD_TEST(testZeroFillPreservesMapping(pas_memory_flavor_mte, 4, false));
    ADD_TEST(testZeroFillPreservesMapping(pas_memory_flavor_protected, 4, true));
    ADD_TEST(testZeroFillPreservesMapping(pas_memory_flavor_protected, 4, false));
    ADD_TEST(testDecommitWithZeroFillPreservesMapping(pas_memory_flavor_plain, 4, true));
    ADD_TEST(testDecommitWithZeroFillPreservesMapping(pas_memory_flavor_plain, 4, false));
    ADD_TEST(testDecommitWithZeroFillPreservesMapping(pas_memory_flavor_mte, 4, true));
    ADD_TEST(testDecommitWithZeroFillPreservesMapping(pas_memory_flavor_mte, 4, false));
    ADD_TEST(testDecommitWithZeroFillPreservesMapping(pas_memory_flavor_protected, 4, true));
    ADD_TEST(testDecommitWithZeroFillPreservesMapping(pas_memory_flavor_protected, 4, false));
    ADD_TEST(testBootstrapProviderFlavor(pas_bootstrap_heap_page_provider, pas_memory_flavor_plain));
    ADD_TEST(testBootstrapProviderFlavor(pas_mte_bootstrap_heap_page_provider, pas_memory_flavor_mte));
}
