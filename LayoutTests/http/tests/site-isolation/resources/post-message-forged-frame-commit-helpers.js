function isFromChild(data)
{
    return typeof data == "string" && data.startsWith("committed:");
}

async function replayChildLoad(t, forgery)
{
    const forger = document.createElement("iframe");
    t.add_cleanup(() => forger.remove());
    const forgerLoaded = waitForMessage(null, (data) => data == "forger loaded");
    forger.src = crossSiteOrigin + "/site-isolation/resources/post-message-forged-frame-commit-forger.html";
    document.body.appendChild(forger);
    await forgerLoaded;

    const childPosted = waitForMessage(null, isFromChild);
    forger.contentWindow.postMessage("create", "*");
    await childPosted;

    const origins = [];
    const recordOrigin = (event) => {
        if (isFromChild(event.data))
            origins.push(event.origin);
    };
    addEventListener("message", recordOrigin);
    t.add_cleanup(() => removeEventListener("message", recordOrigin));

    const replayed = waitForMessage(forger.contentWindow, (data) => data?.replayed !== undefined || data?.failed !== undefined);
    forger.contentWindow.postMessage({ forgery }, "*");
    const result = await replayed;
    assert_equals(result.failed, undefined, "captured the child's load and message");
    return { origins, invalidMessage: result.replayed };
}
