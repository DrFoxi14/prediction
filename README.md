# prediction

Deterministic, explainable musical prediction engine in C++17.

## Current status

- Architecture proposal: v0.3
- Public C++ headers: revised data and API contracts
- Baseline tests: mathematical edge cases and contract checks
- Prediction/scoring implementation: not started

The v1 predictor is monophonic. An optional harmonic_hint in MusicalContext carries chord-tone and bass evidence from IDSR without turning the predictor into a polyphonic engine.

Tonal hypotheses and a measure-indexed time-signature timeline are part of the shared context. Gap mode returns complete, duration-weighted event-sequence hypotheses.

## Build and run contract tests

~~~sh
cmake -S . -B build -DBUILD_TESTING=ON -DCMAKE_CXX_FLAGS="-Wall -Wextra -Wconversion -Werror"
cmake --build build
ctest --test-dir build --output-on-failure
~~~

No third-party dependencies are required. The baseline contract test covers exact rational arithmetic, INT64_MIN magnitude, MIDI boundaries, enharmonic octave boundaries, barline validation, meter changes, tonal state, and parameter defaults. It does not yet test predictive accuracy or runtime.

See ARCHITECTURE.md for formulas, candidate generation, scoring semantics, and implementation constraints.
