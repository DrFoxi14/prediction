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
