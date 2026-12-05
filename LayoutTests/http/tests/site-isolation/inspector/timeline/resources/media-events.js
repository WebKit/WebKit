// Shared by the test pages and their frames, so that every document has the same animations.
document.head.appendChild(document.createElement("style")).textContent = `
@keyframes slide {
    to { transform: translateX(10px); }
}
.box {
    width: 10px;
    height: 10px;
}
.long-animation {
    animation: slide 10s linear;
}
.short-animation {
    animation: slide 100ms linear;
}
.transition {
    transition: width 100ms linear;
}
.transition.run {
    width: 20px;
}
`;

function startCSSAnimation(id, className = "long-animation")
{
    let element = document.createElement("div");
    element.id = id;
    element.className = `box ${className}`;
    document.body.appendChild(element);
    return element;
}

// Resolves once the animation has ended.
function runShortCSSAnimation(id)
{
    let element = startCSSAnimation(id, "short-animation");
    return new Promise((resolve) => {
        element.addEventListener("animationend", () => resolve(), {once: true});
    });
}

// Resolves once the transition has ended.
function runCSSTransition(id)
{
    let element = document.createElement("div");
    element.id = id;
    element.className = "box transition";
    document.body.appendChild(element);
    getComputedStyle(element).width;
    element.classList.add("run");
    return new Promise((resolve) => {
        element.addEventListener("transitionend", () => resolve(), {once: true});
    });
}
