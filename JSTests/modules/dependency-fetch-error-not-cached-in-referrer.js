import { shouldBe } from "./resources/assert.js";

// A fetch error belongs to the module that could not be fetched. The modules between it and the root of the graph are
// not marked as failed, so each import() of them walks their dependencies again and rejects with an error of its own.

async function importError(specifier) {
    try {
        await import(specifier);
    } catch (error) {
        return error;
    }
    throw new Error(`import("${specifier}") should have been rejected`);
}

const rootError = await importError("./dependency-fetch-error-not-cached-in-referrer/root.js");
const intermediateError = await importError("./dependency-fetch-error-not-cached-in-referrer/intermediate.js");

shouldBe(rootError instanceof Error, true);
shouldBe(intermediateError instanceof Error, true);
shouldBe(intermediateError.message, rootError.message);
shouldBe(intermediateError === rootError, false);
