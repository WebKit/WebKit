#!/usr/bin/env python3
"""Bucket a WebContent time profile into the GCDOMPlan section 9 buckets.

Usage: python3 -I bucket_profile.py collapsed.tsv leaf-inline.tsv [--top N] [--unmatched N]

Two attributions are reported, both as % of all WebContent CPU samples (all threads, all
WebContent.Development processes of the build):
  self      - a sample belongs to the first bucket matched walking the *leaf inline chain*
              innermost -> outermost (atos -i), so inlined Node::ref/deref and CheckedPtr counting
              are visible. If nothing in the chain matches and the leaf is in an allocator /
              memset / memcpy, the walk continues up the stack past allocator frames, so malloc/free
              done directly by a node constructor/destructor counts as node allocation/destruction.
              Buckets are disjoint; they sum to <= 100%.
  inclusive - a sample belongs to every bucket that matches any frame of its stack (leaf inline chain
              + all out-of-line frames). Buckets overlap.
"""
import re, sys, collections

B = collections.OrderedDict()
# Order matters for 'self': earlier buckets win when one frame matches several.
B['refnode'] = (
    'node ref/deref (Node::ref/deref/removedLastRef)',
    r'WebCore::Node::(ref|deref|removedLastRef|refAllowingPartiallyDestroyed|derefAllowingPartiallyDestroyed)\(\)'
    r'|WebCore::EventTarget::(ref|deref)\(\)'
    r'|DefaultRefDerefTraits<WebCore::(Node|ContainerNode|Element|Document|Text|CharacterData|HTML\w*Element|SVG\w*Element|ShadowRoot|DocumentFragment)>::(refIfNotNull|derefIfNotNull)'
)
B['refchecked'] = (
    'CheckedPtr/CheckedRef counting (all types)',
    r'(increment|decrement)CheckedPtrCount|CanMakeCheckedPtrBase|CheckedPtr<.*>::(refIfNotNull|derefIfNotNull)'
    r'|CheckedRef<.*>::(CheckedRef|~CheckedRef)\(|m_checkedPtrCount'
)
B['wrapper'] = (
    'wrapper creation and caching',
    r'WebCore::createWrapper\b|WebCore::createWrapper<|toJSNewlyCreated|cacheWrapper|getCachedWrapper|getInlineCachedWrapper'
    r'|setInlineCachedWrapper|WebCore::toJS\(JSC::JSGlobalObject\*, WebCore::JSDOMGlobalObject\*, WebCore::(Node|Element|Document|Text|HTML\w*Element|SVG\w*Element|ContainerNode|EventTarget)&\)'
    r'|createJS\w+Wrapper|createHTMLWrapper|createSVGWrapper|createJSHTMLWrapper|createJSSVGWrapper'
    r'|WebCore::JS(Node|Element|HTML\w*Element|SVG\w*Element|Text|Document|CharacterData|Comment|DocumentFragment|ShadowRoot|Attr)::(create|JS\1|finishCreation)\b'
    r'|WebCore::JSDOMWrapper<.*>::JSDOMWrapper|DOMWrapperWorld::.*[Ww]rapper|JSC::WeakSet::(allocate|findAllocator|addAllocator)'
    r'|JSC::Weak<JSC::JSObject>::Weak|JSC::WeakImpl::WeakImpl|wrapperKey|DOMObjectWrapperMap|ScriptWrappable::setWrapper'
)
B['weak'] = (
    'weak-handle visiting and finalization',
    r'JSC::WeakBlock::|JSC::WeakSet::(sweep|visit|reap|shrink|lastChanceToFinalize|resetAllocator|~WeakSet)'
    r'|JSC::MarkedSpace::(visitWeakSets|reapWeakSets)|isReachableFromOpaqueRoots|WebCore::JS\w*Owner::finalize'
    r'|JSC::WeakHandleOwner::|JSC::Heap::(sweepNextLogicallyEmptyWeakBlock|removeDeadWeakHandles)|JSC::WeakImpl|JSC::weakClear|JSC::WeakSet::'
)
B['nodelife'] = (
    'node allocation and destruction',
    r'WebCore::(Node|ContainerNode|Element|StyledElement|HTMLElement|SVGElement|CharacterData|Text|Comment|Document|DocumentFragment|ShadowRoot|HTML\w*Element|SVG\w*Element|MathML\w*Element)::~\1\b'
    r'|WebCore::(Node|ContainerNode|Element|StyledElement|HTMLElement|SVGElement|CharacterData|Text|Comment|DocumentFragment|HTML\w*Element|SVG\w*Element|MathML\w*Element)::\2\('
    r'|WebCore::(Node|ContainerNode|Element|StyledElement|HTMLElement|SVGElement|CharacterData|Text|Comment|DocumentFragment|HTML\w*Element|SVG\w*Element|MathML\w*Element)::(create|operator new|operator delete)\b'
    r'|WebCore::Document::(createElement|createTextNode|createComment|createDocumentFragment)\b'
    r'|removeDetachedChildren|WebCore::Node::(removedLastRef|willBeDeletedFrom)'
    r'|WebCore::(HTMLElementFactory|SVGElementFactory)::createElement|WebCore::create\w*Constructor\('
    r'|WebCore::Node::operator delete|WebCore::Node::Node\('
    r'|WebCore::ElementRareData::~|WebCore::NodeRareData::~|WebCore::ElementData::destroy|WebCore::(Unique|Shareable)ElementData::'
)
B['barrier'] = (
    'barrier slow paths',
    r'[Ww]riteBarrier\w*[Ss]low|JSC::Heap::addToRememberedSet|operationWriteBarrierSlowPath|operationOSRWriteBarrier'
    r'|barrierSlowPath|JSC::Heap::writeBarrierOpaqueRootSlow'
)
B['marking'] = (
    'GC marking',
    r'JSC::SlotVisitor::|JSC::AbstractSlotVisitor::|JSC::AbstractSlotVisitor\b|::visitChildren(Impl)?\b|::visitOutputConstraints'
    r'|::visitAdditionalChildren|::visitAggregate|visitWeakChildren|JSC::MarkingConstraint|JSC::MarkStack|JSC::GCSegmentedArray'
    r'|JSC::Collector::|JSC::Heap::(markToFixpoint|runFixpointPhase|runConcurrentPhase|runBeginPhase|runEndPhase|runReloopPhase|beginMarking|endMarking|addCoreConstraints|gatherStackRoots|gatherScratchBufferRoots|gatherJSStackRoots|iterateExecutingAndCompilingCodeBlocks|collectInCollectorThread|runCurrentPhase|stopThePeriphery|resumeThePeriphery)|JSC::Collector::runParallelMarkingHelper'
    r'|JSC::ConservativeRoots|JSC::HeapUtil::|JSC::MarkedBlock::(aboutToMark|testAndSetMarked|isMarked|areMarksStale|resetMarks|Handle::didConsumeFreeList)'
    r'|JSC::MarkedSpace::(beginMarking|endMarking|prepareForConservativeScan)|JSC::ParallelHelperClient|WTF::ParallelHelper|JSC::ParallelMarkingClient'
    r'|WebCore::addOpaqueRoot|opaqueRoot|JSC::Heap::visit|JSC::VerifierSlotVisitor|JSC::JSCell::visitChildren|JSC::Structure::visit'
    r'|JSC::SlotVisitor\b|JSC::JSObject::visitButterfly|JSC::CodeBlock::(visit|propagateTransitions|determineLiveness|finalizeUnconditionally)'
    r'|JSC::Heap::(runTaskInParallel|forEachSlotVisitor)'
)
B['sweeping'] = (
    'GC sweeping',
    r'JSC::MarkedBlock::Handle::(sweep|specializedSweep|finishSweepKnowingHeapCellType|stopAllocating|resumeAllocating)'
    r'|JSC::IncrementalSweeper|JSC::Heap::sweep|JSC::MarkedSpace::(sweep|shrink|freeBlock|freeOrShrinkBlock)|JSC::BlockDirectory::(findBlockToSweep|sweep|shrink)'
    r'|HeapCellType::finishSweep|JSC::PreciseAllocation::sweep|JSC::FreeList::|JSC::LocalAllocator::(tryAllocateIn|tryAllocateWithoutCollecting)'
    r'|JSC::JSDestructibleObjectHeapCellType|JSC::IsoHeapCellType|JSC::JSCell::destroy|::destroy\(JSC::JSCell\*\)'
)
B['otherref'] = (
    '(info) other RefCounted/ThreadSafeRefCounted ref/deref, not Node',
    r'WTF::RefCountedBase::(ref|deref)|WTF::RefCounted<.*>::(ref|deref)\(|WTF::ThreadSafeRefCounted\w*<.*>::(ref|deref)\(|ThreadSafeRefCountedBase::(ref|deref)'
)
COMPILED = [(k, re.compile(v[1])) for k, v in B.items()]
PLAN = [k for k in B if k != 'otherref']
# Frame-level exclusions: the functor form of toJSNewlyCreated runs the DOM operation itself.
EXCLUDE = {'wrapper': re.compile(r"toJSNewlyCreated<.*'lambda")}
# Small shared helpers whose cost belongs to the caller's bucket when the caller has one.
DEFER = re.compile(r'containsOpaqueRoot|addOpaqueRoot|containsWebCoreOpaqueRoot|addWebCoreOpaqueRoot|WTF::HashTable|WTF::HashMap|WTF::HashSet|WTF::ConcurrentPtrHashSet|WTF::(Locker|Lock)::|WTF::Lock::')
ALLOC = re.compile(r'^(pas_|bmalloc_|_pas|malloc|free|_free|_malloc|szone_|nanov2_|tiny_|small_|mfm_|_platform_mem|bzero|_platform_bzero|memset|memcpy|memmove|__bzero|WTF::fastMalloc|WTF::fastFree|WTF::fastZeroedMalloc|WTF::fastCompactMalloc|bmalloc::|pas::|WTF::TZone|bmalloc::api::|WTF::FastMalloc|operator new|operator delete|std::__1::__libcpp|_xzm|xzm_)')

def match(frame):
    for k, rx in COMPILED:
        if rx.search(frame) and not (k in EXCLUDE and EXCLUDE[k].search(frame)):
            return k
    return None

collapsed, inl = sys.argv[1], sys.argv[2]
top = int(sys.argv[sys.argv.index('--top') + 1]) if '--top' in sys.argv else 15
unm = int(sys.argv[sys.argv.index('--unmatched') + 1]) if '--unmatched' in sys.argv else 40
chains = {}
for line in open(inl):
    bp, la, a, fr = line.rstrip('\n').split('\t')
    chains[(bp, la, a)] = fr.split('|')

total = 0
selfw = collections.Counter(); incl = collections.Counter()
selfsym = collections.defaultdict(collections.Counter)
inclsym = collections.defaultdict(collections.Counter)
threadw = collections.Counter()
unmatched_leaf = collections.Counter()
procw = collections.Counter()
inline_hits = 0
jitw = 0
checked_types = collections.Counter()
CHECKED_T = re.compile(r'Checked(?:Ptr|Ref)<(?:const )?([\w:]+)|([\w:]+)::(?:increment|decrement)CheckedPtrCount')
NODE_T = re.compile(r'^WebCore::(Node|ContainerNode|Element|StyledElement|HTMLElement|SVGElement|CharacterData|Text|Comment|Document|DocumentFragment|ShadowRoot|HTML\w*Element|SVG\w*Element|MathML\w*Element|Attr)$')
selfthread = collections.defaultdict(collections.Counter)
for line in open(collapsed):
    pid, th, w, bp, la, a, stack = line.rstrip('\n').split('\t', 6)
    w = int(w); total += w; threadw[th] += w; procw[pid] += w
    frames = [f.rsplit('`', 1)[0] for f in stack.split(';')] if stack else ['<no stack>']
    chain = chains.get((bp, la, a))
    if chain:
        inline_hits += w
    else:
        chain = [frames[0]]
    rest = frames[1:]
    # self
    b = None; via = None; deferred = None
    for f in chain:
        b = match(f)
        if b and DEFER.search(f):
            deferred, b = (b, f), None
            continue
        if b: via = f; break
    if b is None and (deferred or ALLOC.search(chain[0]) or DEFER.search(chain[0])):
        for f in rest:
            if ALLOC.search(f) or DEFER.search(f):
                continue
            b = match(f)
            if b: via = f + '  [callee under]'
            break
    if b is None and deferred:
        b, via = deferred
    if b:
        selfw[b] += w; selfsym[b][via] += w; selfthread[b][th] += w
        if b == 'refchecked':
            # which pointee type: first CheckedPtr<T>/CheckedRef<T>/T::incrementCheckedPtrCount in the inline chain
            t = None
            for f in chain:
                m = CHECKED_T.search(f)
                if m: t = m.group(1) or m.group(2); break
            checked_types[t or '(type not visible in inline chain)'] += w
    else:
        unmatched_leaf[chain[0]] += w
    if bp == '?' or chain[0].startswith('0x'):
        jitw += w
    # inclusive
    seen = set()
    for f in chain + rest:
        k = match(f)
        if k and k not in seen:
            seen.add(k); incl[k] += w; inclsym[k][f] += w
pct = lambda x: 100.0 * x / total
print(f'WebContent samples: total weight {total / 1e6:.0f} ms (1 sample = 1 ms) across {len(procw)} processes; '
      f'leaf PCs with inline info: {pct(inline_hits):.1f}%')
print('top threads: ' + ', '.join(f'{t} {pct(w):.1f}%' for t, w in threadw.most_common(8)))
print()
print(f'leaf in unsymbolized (JIT/unknown) code: {pct(jitw):.1f}%')
print()
mt = threadw['Main Thread']
print(f"{'bucket':62s} {'self %':>7s} {'self ms':>8s} {'incl %':>7s} {'incl ms':>8s} {'self % of main thread':>22s}")
for k, (desc, _) in B.items():
    print(f'{desc:62s} {pct(selfw[k]):7.2f} {selfw[k] / 1e6:8.0f} {pct(incl[k]):7.2f} {incl[k] / 1e6:8.0f} {100.0 * selfthread[k]["Main Thread"] / mt:22.2f}')
s = sum(selfw[k] for k in PLAN)
print(f"{'(sum of plan self buckets, excluding info row)':62s} {pct(s):7.2f} {s / 1e6:8.0f}")
r = selfw['refnode'] + selfw['refchecked']
print(f"{'(node ref/deref + CheckedPtr counting, self)':62s} {pct(r):7.2f} {r / 1e6:8.0f}")
nodechk = sum(w for t, w in checked_types.items() if NODE_T.match(t))
print(f"CheckedPtr counting on Node types: {pct(nodechk):.2f}%  (top pointee types: " + ', '.join(f'{t} {pct(w):.2f}%' for t, w in checked_types.most_common(8)) + ')')
print('\nself time by thread per bucket:')
for k, (desc, _) in B.items():
    print(f'  {desc[:45]:45s} ' + ', '.join(f'{t} {pct(w):.2f}%' for t, w in selfthread[k].most_common(3)))
for k, (desc, _) in B.items():
    print(f'\n== {desc}: top self attributions')
    for f, w in selfsym[k].most_common(top):
        print(f'  {pct(w):6.3f}%  {f[:200]}')
    print(f'== {desc}: top inclusive matching frames')
    for f, w in inclsym[k].most_common(min(top, 8)):
        print(f'  {pct(w):6.3f}%  {f[:200]}')
print('\n== top unmatched leaf functions (innermost inline frame), for auditing the patterns')
for f, w in unmatched_leaf.most_common(unm):
    print(f'  {pct(w):6.3f}%  {f[:200]}')
