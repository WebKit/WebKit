#!/usr/bin/env python3
"""M2 bucketing: M0's section-9 buckets (patterns loaded verbatim from bucket_profile.py next to this
script, so M0-order rows stay comparable with M0 and M1) plus the GC DOM runtime buckets of M1 and the
Phase 3 buckets of phase3-spec section 15.1 T: pin-list append and compaction, the Dpin, Dact and Drev
constraints, reconcileAtGCEnd, the weak list, and write-barrier slow paths taken from DOM code.

Usage: python3 -I bucket_profile_m2.py collapsed.tsv leaf-inline.tsv [--top N] [--unmatched N]
                                       [--callers REGEX ...] [--depth N] [--per-process-csv out.csv]
       python3 -I bucket_profile_m2.py --check-symbols BUILD_DIR

Inputs are those of M0 (xctrace_collapse.py and symbolize_leaves.py output). Same attribution rules as
M0 (see bucket_profile.py). Two 'self' orderings are reported:
  M0-order : M0 buckets first, in M0 order, then the GC DOM buckets, then info rows.
             The M0 rows are therefore exactly what M0's script would report on this profile.
  GC-first : the GC DOM buckets first, so any frame that is GC DOM runtime is counted there even if an
             M0 pattern also matches it (e.g. CheckedPtr<Node> -> GCObject::ref after the flip).
Inclusive numbers do not depend on order.

GC-first extras:
  - When a leaf's inline chain matches nothing (or only an allocator / JSC heap / lock helper), the walk
    continues up through such helper frames, so a cell lock or Vector growth under GCMember::set or
    pinListAppendSlow is charged to that GC DOM bucket.
  - A sample in a JSC write-barrier slow path (M0's 'barrier' bucket) whose nearest caller outside JSC's
    barrier code is a WebCore frame (GCMember::set, NodeLink::set, nodeWriteBarrier, ...) is charged to
    'barrier_dom' instead; the rest stays in 'barrier' (JS and JIT code).

--per-process-csv: one row per (WebContent pid, bucket) with self % (GC-first) and inclusive %, each as
  a share of that process's samples. compare_metrics.py --buckets turns two of these (flag off, flag on)
  into Welch confidence intervals with one sample per benchmark process.
--check-symbols BUILD_DIR: lists, for each GC DOM bucket, how many symbols of the build's WebCore match
  its pattern (nm). A bucket with 0 matches is either fully inlined or renamed; check the pattern against
  the runtime before trusting a 0 in the profile. Patterns for code that has not landed (Dact, the pin
  compaction, the death registry, NodeLink) follow phase3-spec section 2 names.
--callers REGEX: for samples having a frame matching REGEX, print the top immediate callers
  (the next out-of-line frame) and the top 'depth' call paths, to find who drives a cost.
"""
import os, re, subprocess, sys, collections

M0 = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'bucket_profile.py')
src = open(M0).read()
ns = {}
exec(src[:src.index('def match(')], ns)  # B, EXCLUDE, DEFER, ALLOC exactly as in M0
M0B, EXCLUDE, DEFER, ALLOC = ns['B'], ns['EXCLUDE'], ns['DEFER'], ns['ALLOC']
M0_KEYS = list(M0B.keys())
M0_PLAN = [k for k in M0_KEYS if k != 'otherref']

# Order matters for 'self' (GC-first): the more specific Phase 3 buckets come before the M1 ones.
G = collections.OrderedDict()
G['gc_pinlist'] = ('GCDOM pin-list append + compaction (pinListAppendSlow, appendPin, compactPins), out-of-line NodeVector roots',
    r'WebCore::GCObject::pinListAppendSlow|WebCore::GCDOMHeap::(appendPin|compactPins\w*|appendYoungPin|compactPinListIfNeeded)\b'
    r'|^(void )?WebCore::GCRootedNodeVector(Base)?(<\d+ul>)?::')
G['gc_dpin'] = ('GCDOM Dpin constraint (GCDOMRootsConstraint, GCDOMHeap::visitRoots)',
    r'WebCore::GCDOMRootsConstraint::|WebCore::GCDOMHeap::visitRoots\b')
G['gc_dact'] = ('GCDOM Dact pending-activity constraint (hasPendingActivity of exposed cells)',
    r'WebCore::GCDOMPendingActivityConstraint::|WebCore::GCDOMHeap::visit(PendingActivity|CellsWithPendingActivity)\w*'
    r'|WebCore::JS\w+::hasPendingActivity\(void const\*\)')
G['gc_drev'] = ('GCDOM Drev revisit list (GCDOMRevisitConstraint, visitRevisitedMembers, registration)',
    r'WebCore::GCDOMRevisitConstraint::|WebCore::GCDOMHeap::(visitRevisitedMembers|appendRevisitedMember)\b'
    r'|WebCore::registerGCMemberForRevisit\b|WebCore::GCMember<.*>::revisit\b|WebCore::GCMemberVector<.*>::revisit\b')
G['gc_dcon'] = ('GCDOM Dcon conditional roots (visitConditionalRoots)',
    r'WebCore::GCDOMConditionalRootsConstraint::|WebCore::GCDOMHeap::visitConditionalRoots\b')
G['gc_weaklist'] = ('GCDOM weak list (clear*WeakPointers at GC end, appendWeak, factory-created hook)',
    r'clearAllWeakPointers|gcClearWeakPointers|clearWeakPointers|WebCore::GCDOMHeap::appendWeak\b'
    r'|WebCore::GCObject::weakPtrFactoryDidCreateImpl|gcAllocatedEventTargetDidCreateWeakPtrImpl|gcObjectForWeakPtrBase')
G['gc_reconcile'] = ('GCDOM reconcileAtGCEnd (pin/conditional/death lists; weak clearing is gc_weaklist)',
    r'WebCore::GCDOMHeap::(reconcileAtGCEnd|didGarbageCollect)\b')
G['gc_death'] = ('GCDOM finalization registry (runAfterDeath, death callbacks)',
    r'WebCore::runAfterDeath\b|WebCore::GCDOMHeap::\w*[Dd]eathCallback\w*')
G['gc_nodelink'] = ('GCDOM node links/members (NodeLink/NodeMember set, nodeWriteBarrier fast path)',
    r'WebCore::NodeLink<|WebCore::NodeMember<|WebCore::NodeMemberVector<|WebCore::nodeWriteBarrier\b')
G['barrier_dom'] = ('write-barrier slow path called from WebCore (DOM stores)', r'(?!)')
G['gc_pin'] = ('GCDOM pin/unpin counting (GCObject::ref/deref, checked-pointer forwarding)',
    r'WebCore::GCObject::(ref|deref|incrementCheckedPtrCount|decrementCheckedPtrCount|decrementCheckedPtrCountWithoutThreadCheck|didConstructGCRoot|didConstructGCRootUnpinned|cellForGCObject)\b'
    r'|WebCore::GCObjectAndCanMakeWeakPtr<.*>::(ref|deref)\(')
G['gc_alloc'] = ('GCDOM allocation (allocateGCObjectImpl, spaceFor, constructCell)',
    r'WebCore::allocateGCObject(Impl)?\b|WebCore::GCDOMHeap::spaceFor|WebCore::currentThreadDOMVM(IfExists)?\b'
    r'|WebCore::GCExposureScope::|WebCore::JS\w+::constructCell\b|WebCore::GCTypeInfo::heapCellType'
    r'|WebCore::\w*Event::operator new\b|WebCore::GCObject::GCObject\(')
G['gc_expose'] = ('GCDOM exposure / inline wrapper (exposeGCObject, setStructure, getCachedGCWrapper)',
    r'WebCore::exposeGCObject|WebCore::exposeCell\b|WebCore::getGCDOMStructure|WebCore::GCDOMHeap::(didExposeCell|appendConditionalRoot)'
    r'|WebCore::getCachedGCWrapper|WebCore::getOrCreateOutOfLineGCWrapper|WebCore::GCTypeInfo::(forCell|tryForCell)\b'
    r'|WebCore::JSDOMGCWrapper<|WebCore::gcWrapperOwnerCell|WebCore::GCDOMHeap::(outOfLineWrapperSpace|isOutOfLineWrapperCell)'
    r'|WebCore::JS\w+::createInertStructure|WebCore::JS\w+::createOutOfLine\b')
G['gc_member'] = ('GCDOM GCMember barriers/locks (GCMember::set/visit, GCMemberVector)',
    r'WebCore::GCMember<|WebCore::GCMemberVector<|WebCore::GCMemberDetail::|WebCore::gcMember(Ref|Deref|Visit)Node'
    r'|WebCore::GCMemberTraits<|WebCore::GCOwner::')
G['gc_visit'] = ('GCDOM per-object tracing (GCTypeInfo::visit, visitGCMembers)',
    r'WebCore::GCTypeInfo::visit\b|::visitGCMembers\b')
G['gc_deferred'] = ('GCDOM deferred work (drainDeferredGCWork, deferDeref, GC-destructor scope)',
    r'WebCore::(drainDeferredGCWork|deferDeref|deferUntilAfterSweep|scheduleDeferredGCWorkDrain|deferredGCWork)\b'
    r'|WebCore::(enterGCDestructor\w*|exitGCDestructor\w*|isInGCDestructor|isInMainVMGCDestructor|isAtSweepTime)\b|WebCore::GCSweepScope')
G['gc_destroy'] = ('GCDOM object destruction at sweep (destroyGCObject<T>)',
    r'WebCore::destroyGCObject<')
G['gc_verify'] = ('(debug) GCDOM embedder-tracing verifier (verifyEmbedderTracing)',
    r'WebCore::GCDOMHeap::verifyEmbedderTracing')
GC_KEYS = list(G.keys())

INFO = collections.OrderedDict()
INFO['event_life'] = ('(info) Event construction/destruction (Event::create, ctors, dtors)',
    r'WebCore::(?!EventTarget|EventLoop|EventHandler|EventListener|EventPath|EventContext|EventDispatcher|EventSender|EventRegion|EventNames|EventQueue|EventTrackingRegion)(\w*Event)::(~\1|\1|create)\b')

ALLB = collections.OrderedDict(list(M0B.items()) + list(G.items()) + list(INFO.items()))
RX = {k: re.compile(v[1]) for k, v in ALLB.items()}
ORDER_M0 = M0_KEYS + GC_KEYS + ['event_life']   # exactly M0's order for the M0 rows
ORDER_GC = GC_KEYS + M0_PLAN + ['otherref', 'event_life']
# Helpers whose cost is charged to the calling GC DOM frame (GC DOM buckets only).
GCHELPER = re.compile(r'^JSC::(JSObject::setStructure|JSCell::setStructure|Structure::|JSCellLock|LocalAllocator::|BlockDirectory::|IsoSubspace|CompleteSubspace|Subspace::|GCClient::|MarkedBlock::|PreciseAllocation::|Heap::collectIfNecessaryOrDefer|Heap::isMarked|isWithinThreshold)'
                      r'|^WTF::(Lock|Locker|Vector|VectorBuffer|Function|RunLoop)|^WTF::.*Lock\b|^JSC::JSCell::(lock|unlock)')

def match_in(frame, order):
    for k in order:
        if RX[k].search(frame) and not (k in EXCLUDE and EXCLUDE[k].search(frame)):
            return k
    return None

def self_bucket(chain, rest, order, helper_rule):
    """M0's self rule, then the GC DOM helper rule."""
    b = None; via = None; deferred = None
    for f in chain:
        b = match_in(f, order)
        if b and DEFER.search(f):
            deferred, b = (b, f), None
            continue
        if b: via = f; break
    if b is None and (deferred or ALLOC.search(chain[0]) or DEFER.search(chain[0])):
        for f in rest:
            if ALLOC.search(f) or DEFER.search(f):
                continue
            b = match_in(f, order)
            if b: via = f + '  [callee under]'
            break
    if b is None and deferred:
        b, via = deferred
    # GC DOM helper rule: leaf in a JSC heap/lock/allocator helper, unmatched or matched only by a
    # generic M0 bucket -> charge the nearest GC DOM frame within 4 out-of-line frames.
    if helper_rule and (b is None or b in ('sweeping', 'marking')) and (GCHELPER.search(chain[0]) or ALLOC.search(chain[0]) or b is None):
        for f in (chain[1:] + rest)[:6]:
            k = match_in(f, GC_KEYS)
            if k:
                return k, f + '  [helper under]'
            if not (GCHELPER.search(f) or ALLOC.search(f) or DEFER.search(f)):
                break
    # Barrier slow paths from DOM code: the nearest frame outside JSC's barrier/remembered-set code.
    if helper_rule and b == 'barrier':
        for f in chain + rest:
            if RX['barrier'].search(f) or BARRIER_INTERNAL.search(f) or ALLOC.search(f):
                continue
            if f.startswith('WebCore::'):
                return 'barrier_dom', f + '  [barrier caller]'
            break
    return b, via


BARRIER_INTERNAL = re.compile(r'^JSC::(Heap::(writeBarrier\w*|addToRememberedSet|mutatorFence|isMarked)|GCSegmentedArray|MarkStackArray|HeapCell::|JSCell::(cellState|setCellState))|^WTF::(Lock|Locker)')


def check_symbols(build):
    candidates = [os.path.join(build, p) for p in ('WebCore.framework/Versions/A/WebCore', 'WebCore.framework/WebCore', 'lib/libWebCore.so', 'libWebCore.dylib')]
    binary = next((c for c in candidates if os.path.exists(c)), None)
    if not binary:
        sys.exit('no WebCore binary under %s' % build)
    r = subprocess.run(['nm', '-C', '--defined-only', binary], capture_output=True, text=True)
    symbols = [line.split(' ', 2)[-1] for line in r.stdout.splitlines() if line.count(' ') >= 2]
    print(f'{binary}: {len(symbols)} defined symbols')
    for k in GC_KEYS:
        if k == 'barrier_dom':
            continue
        n = [x for x in symbols if RX[k].search(x)]
        print(f"{len(n):6d}  {k:14s} {ALLB[k][0]}" + ('' if n else '   <-- no symbol matches (inlined, renamed, or not landed)'))
        for x in n[:3]:
            print(f'          e.g. {x[:160]}')


if '--check-symbols' in sys.argv:
    check_symbols(sys.argv[sys.argv.index('--check-symbols') + 1])
    sys.exit(0)

collapsed, inl = sys.argv[1], sys.argv[2]
arg = lambda n, d: (sys.argv[sys.argv.index(n) + 1] if n in sys.argv else d)
top = int(arg('--top', 15)); unm = int(arg('--unmatched', 40)); depth = int(arg('--depth', 4))
callers = [re.compile(sys.argv[i + 1]) for i, a in enumerate(sys.argv) if a == '--callers']
chains = {}
for line in open(inl):
    bp, la, a, fr = line.rstrip('\n').split('\t')
    chains[(bp, la, a)] = fr.split('|')

total = 0; inline_hits = 0; jitw = 0
threadw = collections.Counter(); procw = collections.Counter()
selfw = {o: collections.Counter() for o in ('m0', 'gc')}
selfsym = {o: collections.defaultdict(collections.Counter) for o in ('m0', 'gc')}
selfthread = {o: collections.defaultdict(collections.Counter) for o in ('m0', 'gc')}
incl = collections.Counter(); inclsym = collections.defaultdict(collections.Counter)
inclthread = collections.defaultdict(collections.Counter)
unmatched_leaf = collections.Counter()
gcsym = collections.Counter()   # GC-first self, by innermost GC DOM symbol
call1 = [collections.Counter() for _ in callers]; callp = [collections.Counter() for _ in callers]; callw = [0 for _ in callers]
perproc_self = collections.defaultdict(collections.Counter)
perproc_incl = collections.defaultdict(collections.Counter)
for line in open(collapsed):
    pid, th, w, bp, la, a, stack = line.rstrip('\n').split('\t', 6)
    w = int(w); total += w; threadw[th] += w; procw[pid] += w
    frames = [f.rsplit('`', 1)[0] for f in stack.split(';')] if stack else ['<no stack>']
    chain = chains.get((bp, la, a))
    if chain: inline_hits += w
    else: chain = [frames[0]]
    rest = frames[1:]
    if bp == '?' or chain[0].startswith('0x'): jitw += w
    for o, order in (('m0', ORDER_M0), ('gc', ORDER_GC)):
        b, via = self_bucket(chain, rest, order, o == 'gc')
        if b:
            selfw[o][b] += w; selfsym[o][b][via] += w; selfthread[o][b][th] += w
            if o == 'gc':
                perproc_self[pid][b] += w
        elif o == 'gc':
            unmatched_leaf[chain[0]] += w
        if o == 'gc' and b == 'barrier_dom':
            incl['barrier_dom'] += w; inclsym['barrier_dom'][via] += w; inclthread['barrier_dom'][th] += w
            perproc_incl[pid]['barrier_dom'] += w
    seen = set()
    full = chain + rest
    for f in full:
        # inclusive: a frame may count toward every bucket whose pattern it matches
        # M0 buckets: M0's rule (the first M0 bucket matching the frame). GC DOM and info
        # buckets: any match.
        ks = [match_in(f, M0_KEYS)] + [kk for kk in GC_KEYS + ['event_life'] if RX[kk].search(f)]
        for kk in ks:
            if kk and kk not in seen:
                seen.add(kk); incl[kk] += w; inclsym[kk][f] += w; inclthread[kk][th] += w
                perproc_incl[pid][kk] += w
    for i, rx in enumerate(callers):
        for j, f in enumerate(full):
            if rx.search(f):
                callw[i] += w
                # first frame above the matched one that does not itself match
                up = [g for g in full[j + 1:] if not rx.search(g)]
                call1[i][up[0] if up else '<root>'] += w
                callp[i][' <- '.join(x[:90] for x in up[:depth])] += w
                break

pct = lambda x: 100.0 * x / total if total else 0
mt = threadw['Main Thread']
print(f'WebContent samples: total weight {total / 1e6:.0f} ms (1 sample = 1 ms) across {len(procw)} processes; leaf PCs with inline info: {pct(inline_hits):.1f}%')
print('top threads: ' + ', '.join(f'{t} {pct(w):.1f}%' for t, w in threadw.most_common(6)))
print(f'leaf in unsymbolized (JIT/unknown) code: {pct(jitw):.1f}%\n')
hdr = f"{'bucket':78s} {'self%M0ord':>10s} {'self%GC1st':>10s} {'incl %':>7s} {'incl ms':>8s} {'self%main(GC1st)':>16s}"
print(hdr)
def row(k):
    d = ALLB[k][0]
    print(f"{d:78s} {pct(selfw['m0'][k]):10.3f} {pct(selfw['gc'][k]):10.3f} {pct(incl[k]):7.3f} {incl[k] / 1e6:8.0f} {100.0 * selfthread['gc'][k]['Main Thread'] / mt if mt else 0:16.3f}")
print('-- M0 plan buckets'); [row(k) for k in M0_PLAN]
print('-- new GC DOM runtime buckets'); [row(k) for k in GC_KEYS]
print('-- info'); [row(k) for k in ('otherref', 'event_life')]
for o, name in (('m0', 'M0-order'), ('gc', 'GC-first')):
    s = sum(selfw[o][k] for k in M0_PLAN); g = sum(selfw[o][k] for k in GC_KEYS)
    print(f'{name}: sum M0 plan self {pct(s):.3f}%   sum GC DOM self {pct(g):.3f}%   ref/deref+CheckedPtr self {pct(selfw[o]["refnode"] + selfw[o]["refchecked"]):.3f}%')
# inclusive union of all GC DOM buckets
print('\nself time by thread (GC-first):')
for k in M0_PLAN + GC_KEYS + ['otherref', 'event_life']:
    print(f'  {ALLB[k][0][:60]:60s} ' + ', '.join(f'{t} {pct(w):.3f}%' for t, w in selfthread['gc'][k].most_common(3)))
for k in GC_KEYS + ['event_life'] + M0_PLAN + ['otherref']:
    print(f'\n== {ALLB[k][0]}: top self attributions (GC-first)')
    for f, w in selfsym['gc'][k].most_common(top):
        print(f'  {pct(w):6.3f}%  {f[:220]}')
    print(f'== {ALLB[k][0]}: top inclusive matching frames')
    for f, w in inclsym[k].most_common(min(top, 10)):
        print(f'  {pct(w):6.3f}%  {f[:220]}')
for i, rx in enumerate(callers):
    print(f'\n== callers of /{rx.pattern}/: {pct(callw[i]):.3f}% inclusive')
    for f, w in call1[i].most_common(top):
        print(f'  {pct(w):6.3f}%  {f[:220]}')
    print(f'   -- top {depth}-deep paths')
    for f, w in callp[i].most_common(top):
        print(f'  {pct(w):6.3f}%  {f[:400]}')
print('\n== top unmatched leaf functions (innermost inline frame, GC-first)')
for f, w in unmatched_leaf.most_common(unm):
    print(f'  {pct(w):6.3f}%  {f[:200]}')

per_process_csv = arg('--per-process-csv', None)
if per_process_csv:
    with open(per_process_csv, 'w') as f:
        f.write('pid,samples_ms,bucket,self_pct_gc_first,incl_pct\n')
        for pid, pw in sorted(procw.items()):
            for k in M0_PLAN + GC_KEYS + ['otherref', 'event_life']:
                f.write(f'{pid},{pw / 1e6:.0f},{k},{100.0 * perproc_self[pid][k] / pw:.5f},{100.0 * perproc_incl[pid][k] / pw:.5f}\n')
