# Unigram 0.1.0

**Copyright © 2026 Jacob Dougherty. All rights reserved.**

This code is public for researchers and testers. For licensing and permissions,
contact [drop0ne@outlook.com](mailto:drop0ne@outlook.com). I’m open to fair,
good-faith proposals. [Read the full notice](LICENSE).

Minimum-cost subword inference over bytes, with one reusable library per
language. Version 0.1.0 is the first release. Each implementation is
original and uses only its language's standard library. No corpus, network,
external tokenizer or accelerator is required.

## Model and decision rule

UG1 is a small vocabulary format for this project. It describes fixed costs.
Corpus fitting, probability normalization, pruning and import of other model
formats are outside this release. Use nonnegative integer costs in millionths
of a natural-log unit when exporting negative log probabilities. The optimizer
also accepts hand-built integer penalties, as in the example. Their sums have
no automatic interpretation as calibrated probabilities.

The wire representation is strict ASCII, using a single tab for each separator
and LF after every line, including the last. Open in binary mode.

- The first line contains UG1, a tab and the fallback cost.
- Every subsequent row contains a cost, a tab and lowercase hexadecimal bytes.
  Each piece has 1 to 32 bytes. Learned pieces must be unique.
- Costs are unsigned decimal integers from 0 to 1,000,000,000, with no signs
  or leading zeroes. A single zero is valid. No blank lines or comments.
- IDs 0 through 255 always represent the corresponding raw byte and use
  the fallback cost. Learned rows receive IDs starting at 256 in file order.
  A learned single byte can compete with the built-in fallback.
- File size is at most 1 MiB with up to 65,280 learned rows. Keep the exact
  model with encoded IDs. Validate the model hash separately when distributing
  it. Syntax checks alone cannot detect every change to a valid vocabulary.

The encoder computes the minimum total cost of every suffix, from the end
of the input back to the start. It considers all matching learned pieces and
the one-byte fallback at every position. Equal-cost paths prefer the smaller
first ID. The suffix uses the same rule, giving the lexicographically smallest
complete ID sequence. Scores are exact integers. Input is limited to 262,144
bytes, so even the maximum fallback path costs at most 262,144,000,000,000.
Decoding accepts at most 262,144 IDs, producing at most 8 MiB of bytes.

No text normalization or word boundaries are imposed. UTF-8 may split within
a character. Decode the full result before converting bytes back to text.
The supplied example.ug1 assigns cost 1 to ab, abc and cd and fallback cost
100. For abcd, greedy abc plus d would cost 101. The optimum is ab plus cd,
IDs 256 and 258, total cost 2.

## Copy one implementation

Run the following programs from the project root. They embed the small
example to make the exact framing visible.

### Python 3.9+

Copy python/unigram.py. Invalid types raise TypeError and invalid values or
limits raise ValueError. MemoryError propagates to the caller.

~~~python
from python.unigram import Model

m = Model(b"UG1\t100\n1\t6162\n1\t616263\n1\t6364\n")
r = m.encode(b"abcd")
assert r.ids == [256, 258] and r.score == 2
assert m.decode(r.ids) == b"abcd"
~~~

### C++17

Copy cpp/unigram.hpp. Pass length-aware strings for binary input. Invalid
data or sizes raise std::invalid_argument or std::length_error. Allocation
failures propagate as std::bad_alloc.

~~~cpp
#include "cpp/unigram.hpp"
#include <cassert>

int main() {
    const auto m = unigram::Model::load("UG1\t100\n1\t6162\n1\t616263\n1\t6364\n");
    const auto r = m.encode("abcd");
    assert((r.ids == std::vector<std::uint16_t>{256, 258}));
    assert(r.score == 2 && m.decode(r.ids) == "abcd");
}
~~~

### C11

Copy c/unigram.h and compile c/unigram.c with the caller. Lengths are explicit.
Output pointers must be valid, distinct and separate from inputs. Release all
successful result buffers with free, and release the model with ug_free.
UG_INVALID, UG_LIMIT and UG_NOMEM indicate invalid input, a capacity limit
and an allocation failure respectively.

~~~c
#include "c/unigram.h"
#include <stdlib.h>
#include <string.h>

int main(void) {
    const uint8_t model[] = "UG1\t100\n1\t6162\n1\t616263\n1\t6364\n";
    const uint8_t text[] = "abcd";
    ug_model *m = NULL;
    uint16_t *ids = NULL;
    uint8_t *raw = NULL;
    uint64_t score = 0;
    size_t count = 0, n = 0;
    int failed = ug_load(model, sizeof model - 1, &m) != UG_OK ||
        ug_encode(m, text, 4, &ids, &count, &score) != UG_OK ||
        count != 2 || ids[0] != 256 || ids[1] != 258 || score != 2 ||
        ug_decode(m, ids, count, &raw, &n) != UG_OK ||
        n != 4 || memcmp(text, raw, n) != 0;
    free(ids);
    free(raw);
    ug_free(m);
    return failed;
}
~~~

## Verification and limits

From the root, use a POSIX shell, Make, Python and GCC-compatible compilers.
The test adapter links the two native implementations for comparison.
Applications require only their chosen library.

~~~sh
make test
make bench
ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 make sanitize
make clean
~~~

The ordinary and ASan/UBSan runs passed 337 shared cases, including 300 seeded
comparisons with exhaustive segmentation, 26 rejected inputs, fallback bytes,
a non-greedy optimum, ties, maximum input length and ID 65,535. Leak checking
was disabled under tracing. The three guide examples also passed.

One x86-64 Linux run with GCC 14.2 at -O2 and Python 3.12.16 encoded 262,144
bytes of repeated abcd in 0.008628 s in C, 0.015853 s in C++ and 0.649219 s
in Python. All produced 131,072 IDs with score 131,072. These measurements
cover encoding only on a tiny model. Larger vocabularies and longer matching
prefixes can substantially increase runtime. This exact decoder buffers the
whole input and uses linear auxiliary memory for the suffix scores and choices.
