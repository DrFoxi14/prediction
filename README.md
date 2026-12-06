# prediction

Deterministic, explainable musical prediction core in C++17.

## Core boundary

The core consumes only sound events and exact musical time. A \`MusicalEvent\` contains Note/Rest type, optional MIDI pitch, exact onset and duration in quarter-note beats, and velocity.

The engine is independent of notation systems and external applications. Optional \`MeterHint\` and \`HarmonicHint\` improve inference but are not required.

## Architecture

- Layer 1: Micro / inertia, rhythmic continuity, and Rest scoring.
- Layer 2: Tonal hypotheses, implicit harmonic function, pulse and phrase inference.
- Layer 3: Bounded multi-order structural suffix matching.
- Mechanism 4: Deterministic online adaptation from per-layer prediction surprise.
- Modes: Forward Top-K and duration-normalized Gap / Infill.

See [ARCHITECTURE.md](ARCHITECTURE.md) for formulas, invariants, and scope.

## Build and run tests

~~~sh
cmake -S . -B build -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS="-Wall -Wextra -Wpedantic -Wconversion -Werror"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
~~~

The test suite covers exact-time arithmetic, public contracts, forward prediction, read-only forecast receipts, stale-revision rejection, layer distributions, bounded adaptation, and exact-duration infill.

The predictor uses fixed finite candidate vocabularies and deterministic tie-breaking. Runtime and musical accuracy depend on event history, parameter choices, and input quality; the repository does not claim a hardware-independent latency guarantee.


## Empirical benchmark

The first verified JSMel benchmark is published in [benchmarks/results/2026-12-06-jsmel-benchmark.md](benchmarks/results/2026-12-06-jsmel-benchmark.md), with machine-readable metrics in [JSON](benchmarks/results/2026-12-06-jsmel-benchmark.json).

Headline result: 96.39% candidate coverage, 10.29% exact Hit@1, and 24.06% exact Hit@5 across 7,481 prequential predictions. Memory was the strongest individual layer on this monophonic melody corpus. The paired static/adaptive comparison showed only a small one-hit improvement, so the current evidence does not establish a material benefit from online adaptation.

The corpus archive supplied 544 complete pitch/duration pairs although the Zenodo record describes 547 melodies. The report documents this mismatch and the limits of the bounded Infill search. This is an initial symbolic monophonic benchmark, not an audio or polyphonic benchmark.
