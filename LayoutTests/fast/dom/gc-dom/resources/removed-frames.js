// Helpers for tests that check that the documents of removed frames are collected.
//
// The conservative stack scan can keep a removed frame's document alive without any leak. Debug builds leave
// many stack slots of live C++ frames uninitialized, and stale pointers to cells of the frame's global object
// survive in them across any number of collections. (Seen: the Structure of the frame's $vm object, which the
// test harness creates while it sets up the frame. A Structure references its global object, and the frame's
// global object references its document. Also seen, in Debug under load, before CommonVM.cpp cleared the dead stack
// on run loop entry: a stale pointer to a cell of the frame's tree in the live frame of the main thread's outermost
// run loop, __CFRunLoopRun.) A real leak, such as a pin, keeps the document of every frame alive, so these helpers
// test several frames and allow a third of them to survive. One survivor of four was not enough: in Debug,
// text-track-cue-gc.html had two of four documents kept by such stale slots in about half of its runs under
// run-webkit-tests load. (With the run loop frame cleared, Release under load still has a survivor that a later
// collection frees in about 4% of these tests' runs.)

var removedFramesCount = 6;
var removedFramesAllowedToSurvive = 2;

// Loads removedFramesCount frames of url one after another, awaits prepare(frame) for each, then removes them all.
// Returns their document identifiers. Keep no references to the frames' windows, documents or nodes.
async function loadAndRemoveFrames(url, prepare)
{
    var frames = [];
    var identifiers = [];
    for (var i = 0; i < removedFramesCount; ++i) {
        var frame = document.createElement("iframe");
        await new Promise(resolve => {
            frame.onload = resolve;
            frame.src = url;
            document.body.appendChild(frame);
        });
        if (prepare)
            await prepare(frame);
        identifiers.push(internals.documentIdentifier(frame.contentDocument));
        frames.push(frame);
    }
    for (var frame of frames)
        frame.remove();
    return identifiers;
}

function aliveDocumentCount(identifiers)
{
    return identifiers.filter(identifier => internals.isDocumentAlive(identifier)).length;
}

// Collects until at most removedFramesAllowedToSurvive of the documents are alive and isDone() (if given) is true.
async function collectRemovedFrameDocuments(identifiers, isDone)
{
    for (var i = 0; i < 50; ++i) {
        gc();
        if (aliveDocumentCount(identifiers) <= removedFramesAllowedToSurvive && (!isDone || isDone()))
            return;
        await new Promise(resolve => setTimeout(resolve, 10));
    }
}
