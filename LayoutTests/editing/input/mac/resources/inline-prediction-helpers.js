const editor = document.getElementById("editor");

function type(text)
{
    for (const character of text)
        document.execCommand("insertText", false, character);
}

// AppKit handles key events itself during a prediction, and reports the text typed so far each time.
async function updatePrediction(text, typedLength)
{
    await UIHelper.setInlinePrediction(text, typedLength);
    await UIHelper.ensurePresentationUpdate();
}

async function startPrediction(text, typedLength)
{
    // AppKit clears any marked text before each new prediction.
    textInputController.setMarkedText("", 0, 0);
    await updatePrediction(text, typedLength);
}

async function endPrediction(typedText)
{
    await updatePrediction(typedText, typedText.length);
}

function start(value)
{
    editor.value = value;
    editor.focus();
    editor.setSelectionRange(value.length, value.length);
}

function moveCaretToEnd()
{
    editor.setSelectionRange(editor.value.length, editor.value.length);
}

function text()
{
    const { value, selectionStart, selectionEnd } = editor;
    const selection = selectionStart === selectionEnd ? "|" : `[${value.slice(selectionStart, selectionEnd)}]`;
    return value.slice(0, selectionStart) + selection + value.slice(selectionEnd);
}

function renderedText(element = editor)
{
    return internals.elementRenderTreeAsText(element)
        .split("\n")
        .filter(line => line.includes("text run"))
        .map(line => line.match(/"(.*)"$/)[1])
        .join("")
        .replaceAll("\\x{A0}", " ");
}
