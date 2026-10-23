import { x, setX, setY } from "../cyclic-module-closure-var-write-before-body-link.js";

setX(0);

try {
    setY(0);
} catch { }

export function readXFromImporter() { return x; }
