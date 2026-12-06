# prediction

Deterministic, explainable musical prediction core in C++17.

## Core boundary

The core consumes only sound events and exact musical time. A MusicalEvent contains Note/Rest type, optional MIDI pitch, exact onset and duration in quarter-note beats, and velocity.

The engine is independent of notation systems and external applications. Optional MeterHint and HarmonicHint improve inference but are not required.

## Architecture

- Layer 1: Micro / inertia, rhythmic continuity, and Rest scoring.
- Layer 2: Tonal hypotheses, implicit harmonic function, pulse and phrase inference.
- Layer 3: Bounded multi-order structural suffix matching.
- Mechanism 4: Deterministic online adaptation from per-layer prediction surprise.
- Modes: Forward Top-K and duration-normalized Gap / Infill.

See ARCHITECTURE.md for formulas and contract details.

## Build and run contract tests

~~~sh
cmake -S . -B build -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS="-Wall -Wextra -Wconversion -Werror"
cmake --build build
ctest --test-dir build --output-on-failure
~~~

The current test target validates public data types and mathematical contracts only. It does not yet test predictive accuracy, online adaptation behavior, or runtime. No .cpp predictor implementation is included in this stage.
