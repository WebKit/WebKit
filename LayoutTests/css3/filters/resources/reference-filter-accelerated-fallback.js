insertFilteredBoxes([
    // The color space changes in the middle of the filter.
    { primitives: `
        <feComponentTransfer color-interpolation-filters="sRGB"><feFuncR type="linear" slope="0.5"/></feComponentTransfer>
        <feColorMatrix type="saturate" values="0.3" color-interpolation-filters="linearRGB"/>` },

    // This pushes alpha above 1.
    { primitives: `<feColorMatrix type="matrix" values="1 0 0 0 0  0 1 0 0 0  0 0 1 0 0  0 0 0 5 0"/>` },

    // The second blend shows whether the first one was cropped to its primitive subregion.
    { primitives: `
        <feComponentTransfer result="faded"><feFuncA type="linear" slope="0.5"/></feComponentTransfer>
        <feBlend in="SourceGraphic" in2="faded" x="10%" y="10%" width="60%" height="60%"/>
        <feBlend in2="faded"/>` },

    // These primitives are not accelerated.
    { primitives: `<feColorMatrix type="hueRotate" values="90"/>` },
    { primitives: `<feColorMatrix type="luminanceToAlpha"/>` },
    { primitives: `<feGaussianBlur stdDeviation="3"/><feComponentTransfer><feFuncA type="linear" slope="5"/></feComponentTransfer>` },
    { primitives: `<feMorphology operator="dilate" radius="2"/>` },
]);

// The color space changes between two filters, and a reference filter is mixed with a filter function.
document.body.insertAdjacentHTML("beforeend", `
    <svg>
        <filter id="srgb" color-interpolation-filters="sRGB"><feComponentTransfer><feFuncR type="linear" slope="0.5"/></feComponentTransfer></filter>
        <filter id="linear-rgb"><feColorMatrix type="saturate" values="0.3"/></filter>
    </svg>
    <div class="box gradient" style="filter: url(#srgb) url(#linear-rgb)"></div>
    <div class="box gradient" style="filter: url(#linear-rgb) blur(2px)"></div>
    <div class="box gradient" style="filter: url(#linear-rgb) url(#does-not-exist)"></div>`);
