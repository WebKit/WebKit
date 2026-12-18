# Reviewing WebKit changes

Project-wide review rules for agents, whether reviewing someone else's change or checking your own before upload. Rule IDs are stable so findings can cite them, for example "M2".

Also read every `AGENTS.md` and `REVIEW.md` in the directories of the changed files, up to the root. Rules for a single area, such as its invariants, test policy and not-defects, belong in that directory's `REVIEW.md`, not here.

The bar for changing this file is high. Entries state WebKit-specific rules and facts, not general C++ advice. If a patch makes an entry inaccurate, fix or delete the entry in the same patch. Don't reuse a deleted entry's ID.

## Memory safety

Rules from the [Safer C++ Guidelines](https://github.com/WebKit/WebKit/wiki/Safer-CPP-Guidelines). The static analyzer on the `mac-safer-cpp` and `ios-safer-cpp` EWS queues enforces smart pointer use for call arguments, local variables, data members and lambda captures, and Cocoa builds enable `-Wunsafe-buffer-usage`. Don't repeat their findings. Neither sees code that only non-Cocoa ports build, so review that code against the guidelines directly. The rules below are the ones they don't check.

- **M1** Initialize locals directly (`Ref foo = m_foo;`, `RefPtr bar = baz();`), not with `protect()`. `protect()` exists to avoid a local: `protect(m_foo)->bar()`.
- **M2** Smart pointer data members that are never reassigned, including ones set with `lazyInitialize()`, are `const`.
- **M3** A `RefPtr` made from a `WeakPtr` or a nullable getter is null-checked before use.
- **M4** `ASSERT` doesn't run in release builds. A check that protects memory safety needs a release path: an early return, `RELEASE_ASSERT` or `MESSAGE_CHECK` (S1).
- **M5** A new `WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN` region needs a reason.

## Security and process boundaries

- **S1** Treat the WebContent process as compromised. The UI, Network and GPU processes validate every message from WebContent: identifiers, sizes, indices, enum values, and whether the sender may act on the page, frame or origin the message names. Input a well-behaved WebContent process can never send fails a `MESSAGE_CHECK`, which terminates the sender. If the input can legitimately race, such as naming an object that was just destroyed, the handler returns early instead.
- **S2** Validate at decode where possible: `[Validator=...]` in `*.serialization.in` files, and `[EnabledBy=...]` on the messages of a feature behind a preference, so the endpoint rejects them while the feature is off.
- **S3** Size and offset arithmetic on untrusted input is checked, with `CheckedSize`, `CheckedUint64` and friends or with `std::span` subspans, before the result is used to allocate, copy or index.

## Layering, threading and performance

- **L1** Dependencies point one way: WTF, then JavaScriptCore, then WebCore, then WebKit. PAL sits under WebCore and doesn't include WebCore headers, and `Source/WebCore/platform` doesn't include the rest of WebCore. Don't add exceptions. Move the code, or pass in what it needs.
- **L2** WebCore doesn't know about processes or IPC. It reaches the embedder through client interfaces such as `ChromeClient` and `LocalFrameLoaderClient`, which WebKit implements.
- **L3** `String`, `AtomString` and ordinary ref-counted objects aren't thread-safe. Data crossing threads goes through `isolatedCopy()` or `crossThreadCopy()`. Objects shared across threads are `ThreadSafeRefCounted`, with a `DestructionThread` if they must be destroyed on the main thread. Members protected by a lock are `WTF_GUARDED_BY_LOCK`.
- **L4** Code that must run on a particular thread asserts that thread, for example with `assertIsMainThread()` or `ASSERT(RunLoop::isMain())`.
- **L5** Heap-allocated classes and structs use `WTF_MAKE_TZONE_ALLOCATED` or `WTF_MAKE_STRUCT_TZONE_ALLOCATED`.
- **L6** Hot paths (style, layout, painting, per-resource loading, frequently called DOM APIs) don't gain per-item allocations or IPC. New synchronous IPC from the WebContent process blocks its main thread and needs a reason.

## API and build idioms

- **A1** Prefer an `enum class : bool` to a `bool` parameter when callers would pass a constant ([code style](https://webkit.org/code-style-guidelines/#names-enum-to-bool)).
- **A2** Headers forward-declare rather than include where they can. Each `.cpp` includes what it uses, even if the file compiles without the include: unified builds compile several `.cpp` files together, so a missing include breaks only when the bundles change or another port builds the file. Inline and template definitions usually need the matching `*Inlines.h`.
- **A3** `HAVE`, `USE` and `ENABLE` branches for OS versions older than the minimum supported are dead code. Delete them rather than extend them. Check `Configurations/WebKitTargetConditionals.xcconfig` for the minimum supported Apple OS deployment targets.

## Comments

- **C1** No comments that restate the code, narrate the change ("this patch", "now we") or tell the story of a bug. Why a change was made goes in the commit message.
- **C2** A comment says what the code can't: an invariant, a non-obvious reason, a quoted spec step, or a `FIXME:` linking a bug. Keep it plain. Reviewers reject padded or AI-sounding prose.

## Specs, interop and feature flags

- **F1** Web-facing behavior follows the spec. Code implementing a spec algorithm links the section and keeps its steps and names. Where the spec is unclear or other engines differ from it, the commit message says what Blink and Gecko do.
- **F2** New web-facing features and risky behavior changes go behind a preference in `Source/WTF/Scripts/Preferences/UnifiedWebPreferences.yaml`, off by default at first. With the preference off, behavior and the web-exposed surface (IDL, CSS parsing, IPC endpoints) are unchanged.

## Tests and commit messages

- **T1** Every behavior change has a test, or the commit message explains why one isn't practical. A leftover `No new tests. (OOPS!)` line blocks landing.
- **T2** Spec-defined web behavior is tested with a WPT under `LayoutTests/imported/w3c/web-platform-tests/` that can go upstream, not a new `fast/` test. Tests that need `internals` or `testRunner` go in WebKit's own `LayoutTests` directories, API behavior in `Tools/TestWebKitAPI`, and JavaScript engine behavior in `JSTests`.
- **T3** Layout tests turn on features with a `<!-- webkit-test-runner [ FeatureName=true ] -->` header rather than `internals.settings`. New script tests use `resources/js-test.js`, not `js-test-pre.js` and `js-test-post.js`.
- **T4** The commit message follows the template `git webkit` generates (title, bug URL, `Reviewed by` line, explanation, changed files and functions) and describes the patch as it now stands. A PR lands as a single commit.

## Not defects

These look wrong but are correct.

- **N1** A member function without a `protectedThis` local. Its callers must hold a smart pointer to the object, and the analyzer checks that they do. Older code still has the local.
- **N2** A call without a stack smart pointer when the callee is a trivial inline function or marked `NODELETE`, or the object is a `const Ref` or `const RefPtr` data member. The analyzer accepts these.
- **N3** A lambda capturing `this` or a raw pointer when it's passed to a `NOESCAPE` parameter and runs synchronously. Its captures live as long as locals.
- **N4** `Reviewed by NOBODY (OOPS!).` in a PR under review. The merge queue replaces it with the approving reviewers. Any other `(OOPS!)` blocks landing.
- **N5** A `[ macOS ]` or `[ iOS ]` prefix on a path in a `SaferCPPExpectations/` file. It marks a platform-specific expectation.
