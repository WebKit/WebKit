#!/bin/sh

set -e

ARGS=("$@")

cd $SRCROOT

if [ -z "${BUILD_SCRIPTS_DIR}" ]; then
    BUILD_SCRIPTS_DIR="${WTF_BUILD_SCRIPTS_DIR}"
fi

if [ $# -eq 0 ]; then
    echo "Using unified source list files: Sources.txt, SourcesCocoa.txt, Shared/Sources.txt, Shared/SourcesCocoa.txt, GPUProcess/Sources.txt, GPUProcess/SourcesCocoa.txt, Platform/Sources.txt, Platform/SourcesCocoa.txt"
fi

# generate_bundles PREFIX CPP_COUNT ARC_MM_COUNT NON_ARC_MM_COUNT LIST...
# Each image's bundles have their own prefix, so its target compiles a fixed set of files. The counts are what the
# generator's errors call UnifiedSourceCppFileCount, UnifiedSourceMmFileCount and UnifiedSourceNonARCMmFileCount.
generate_bundles() {
    prefix="$1"
    cpp="$2"
    arc="$3"
    non_arc="$4"
    shift 4
    /usr/bin/env python3 "${BUILD_SCRIPTS_DIR}/generate-unified-source-bundles.py" --derived-sources-path "${BUILT_PRODUCTS_DIR}/DerivedSources/WebKit" --source-tree-path "${SRCROOT}" --max-cpp-bundle-count ${cpp} --max-c-bundle-count 0 --max-obj-c-bundle-count ${arc} --max-non-arc-obj-c-bundle-count ${non_arc} --bundle-filename-prefix "${prefix}" "$@" "${ARGS[@]}" > /dev/null
}

generate_bundles "" 117 14 69 Sources.txt SourcesCocoa.txt
generate_bundles "Shared" 19 3 16 Shared/Sources.txt Shared/SourcesCocoa.txt
generate_bundles "GPUProcess" 23 3 4 GPUProcess/Sources.txt GPUProcess/SourcesCocoa.txt
generate_bundles "Platform" 5 2 3 Platform/Sources.txt Platform/SourcesCocoa.txt
