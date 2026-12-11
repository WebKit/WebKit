// Runs three animation callbacks that each force a layout, and resolves with their identifiers in a later task, once
// the rendering frame of the last callback has ended.
function renderFrames()
{
    return new Promise((resolve) => {
        let box = document.getElementById("box");
        let callbackIdentifiers = [];

        function update()
        {
            box.style.width = `${box.offsetWidth + 1}px`;
            box.offsetWidth;

            if (callbackIdentifiers.length < 3)
                callbackIdentifiers.push(requestAnimationFrame(update));
            else
                setTimeout(() => resolve(callbackIdentifiers), 0);
        }

        callbackIdentifiers.push(requestAnimationFrame(update));
    });
}
