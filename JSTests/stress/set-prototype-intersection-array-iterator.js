function shouldBe(a, b, testname) {
    if (a !== b)
        throw new Error(`${testname}: Expected ${b} but got ${a}`);
}

class SetLikeArray extends Array {
    get size() {
        return this.length;
    }

    has(value) {
        return this.includes(value);
    }

    keys() {
        return this.values();
    }
}

// When other.size >= thisSet.size, Set.prototype.intersection iterates thisSet
// and calls other.has() without invoking other.keys().
{
    const set1 = new Set([1, 2, 3, 4, 5]);
    const other = new SetLikeArray(3, 4, 5, 6, 7, 8);

    let hasGet = 0;
    let hasCall = 0;
    Object.defineProperty(other, "has", {
        get() {
            hasGet++;
            return function (value) {
                hasCall++;
                return SetLikeArray.prototype.has.call(this, value);
            };
        }
    });

    let keysGet = 0;
    let keysCall = 0;
    Object.defineProperty(other, "keys", {
        get() {
            keysGet++;
            return function () {
                keysCall++;
                return SetLikeArray.prototype.keys.call(this);
            };
        }
    });

    const result = set1.intersection(other);

    shouldBe(result.size, 3, "larger other: size");
    shouldBe(result.has(3), true, "larger other: has(3)");
    shouldBe(result.has(4), true, "larger other: has(4)");
    shouldBe(result.has(5), true, "larger other: has(5)");

    shouldBe(hasGet, 1, "larger other: hasGet");
    shouldBe(hasCall, 5, "larger other: hasCall");
    shouldBe(keysGet, 1, "larger other: keysGet");
    shouldBe(keysCall, 0, "larger other: keysCall");
}

// When thisSet.size > other.size, Set.prototype.intersection calls other.keys()
// and iterates the returned JSArrayIterator via forEachInIteratorProtocol.
{
    const set1 = new Set([1, 2, 3, 4, 5, 6]);
    const other = new SetLikeArray(3, 4, 5);

    let hasGet = 0;
    let hasCall = 0;
    Object.defineProperty(other, "has", {
        get() {
            hasGet++;
            return function (value) {
                hasCall++;
                return SetLikeArray.prototype.has.call(this, value);
            };
        }
    });

    let keysGet = 0;
    let keysCall = 0;
    Object.defineProperty(other, "keys", {
        get() {
            keysGet++;
            return function () {
                keysCall++;
                return SetLikeArray.prototype.keys.call(this);
            };
        }
    });

    const result = set1.intersection(other);

    shouldBe(result.size, 3, "smaller other: size");
    shouldBe(result.has(3), true, "smaller other: has(3)");
    shouldBe(result.has(4), true, "smaller other: has(4)");
    shouldBe(result.has(5), true, "smaller other: has(5)");

    shouldBe(hasGet, 1, "smaller other: hasGet");
    shouldBe(hasCall, 0, "smaller other: hasCall");
    shouldBe(keysGet, 1, "smaller other: keysGet");
    shouldBe(keysCall, 1, "smaller other: keysCall");
}

// Using inherited Array.prototype.keys() (JSArrayIterator with IterationKind::Keys)
{
    class IndexSetLikeArray extends Array {
        get size() {
            return this.length;
        }

        has(index) {
            return index in this;
        }
    }

    const set1 = new Set([0, 2, 4, 6, 8]);
    const other = new IndexSetLikeArray("a", "b", "c"); // keys() yields 0, 1, 2

    const result = set1.intersection(other);
    shouldBe(result.size, 2, "inherited keys(): size");
    shouldBe(result.has(0), true, "inherited keys(): has(0)");
    shouldBe(result.has(2), true, "inherited keys(): has(2)");
}

// Sparse SetLikeArray (holes yield undefined)
{
    const set1 = new Set([1, undefined, 3, 4, 5]);
    const other = new SetLikeArray(1, 2, 3);
    delete other[1];

    const result = set1.intersection(other);
    shouldBe(result.size, 3, "sparse other: size");
    shouldBe(result.has(1), true, "sparse other: has(1)");
    shouldBe(result.has(undefined), true, "sparse other: has(undefined)");
    shouldBe(result.has(3), true, "sparse other: has(3)");
}

// JSArrayIterator with custom own "next" property bypasses the fast path
{
    const set1 = new Set([10, 20, 30, 40, 50]);
    const other = new SetLikeArray(1, 2);
    other.keys = function () {
        const iter = this.values();
        let count = 0;
        iter.next = () => {
            if (count === 0) {
                count++;
                return { value: 20, done: false };
            }
            if (count === 1) {
                count++;
                return { value: 40, done: false };
            }
            return { value: undefined, done: true };
        };
        return iter;
    };

    const result = set1.intersection(other);
    shouldBe(result.size, 2, "custom own next: size");
    shouldBe(result.has(20), true, "custom own next: has(20)");
    shouldBe(result.has(40), true, "custom own next: has(40)");
}
