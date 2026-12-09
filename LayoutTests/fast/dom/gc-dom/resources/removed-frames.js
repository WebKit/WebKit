
var removedFramesCount = 6;
var removedFramesAllowedToSurvive = 2;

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

async function collectRemovedFrameDocuments(identifiers, isDone)
{
    for (var i = 0; i < 50; ++i) {
        gc();
        if (aliveDocumentCount(identifiers) <= removedFramesAllowedToSurvive && (!isDone || isDone()))
            return;
        await new Promise(resolve => setTimeout(resolve, 10));
    }
}
