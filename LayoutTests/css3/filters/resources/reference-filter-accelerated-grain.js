const sRGB = `color-interpolation-filters="sRGB"`;

insertFilteredBoxes([
    { primitives: grainPrimitives },
    { primitives: grainPrimitives, attributes: sRGB },

    { primitives: `<feTurbulence type="fractalNoise" baseFrequency="0.05" numOctaves="2" seed="3"/>` },
    { primitives: `<feTurbulence type="turbulence" baseFrequency="0.02 0.08" numOctaves="3"/>` },
    { primitives: `<feTurbulence type="fractalNoise" baseFrequency="0.03" stitchTiles="stitch"/>` },
    { primitives: `<feTurbulence type="turbulence" baseFrequency="0.05" x="20%" y="30%" width="50%" height="40%"/>`, attributes: sRGB },

    { primitives: `<feColorMatrix type="saturate" values="0.3"/>` },
    { primitives: `<feColorMatrix type="saturate" values="0.5"/>`, attributes: `${sRGB} x="0" y="0" width="80%" height="80%"` },

    { primitives: `<feComponentTransfer><feFuncR type="table" tableValues="1 0.3 0.6"/><feFuncG type="discrete" tableValues="0 0.5 1"/><feFuncB type="gamma" amplitude="0.8" exponent="2" offset="0.1"/></feComponentTransfer>` },
    { primitives: `<feComponentTransfer><feFuncR type="linear" slope="0.5" intercept="0.25"/><feFuncG type="linear" slope="2" intercept="-0.5"/><feFuncB type="linear" slope="-1" intercept="1"/><feFuncA type="linear" slope="2"/></feComponentTransfer>`, attributes: sRGB },

    { primitives: `<feColorMatrix type="saturate" values="0.2"/><feComponentTransfer><feFuncA type="linear" slope="0.5"/></feComponentTransfer><feBlend in2="SourceAlpha"/>` },

    { primitives: grainPrimitives, background: "black" },
]);
