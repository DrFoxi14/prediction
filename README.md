# prediction

Deterministic, explainable musical prediction engine in C++17.

## Current status

- Architecture proposal: v0.2
- Public C++ headers: initial contract layer
- Baseline tests: data-model and API contract checks
- Prediction/scoring implementation: not started

The v1 predictor is monophonic. An optional **harmonic_hint** in **MusicalContext** carries chord-tone and bass evidence from IDSR without turning the predictor into a polyphonic engine.

## Build and run contract tests

~~~sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
~~~

No third-party dependencies are required. The current test target validates public data types, exact-rational invariants, pitch spelling, rest representation, meter validation, and the distinct Gap return type. It does not yet test predictive accuracy or runtime.

See [ARCHITECTURE.md](ARCHITECTURE.md) for formulas, candidate generation, scoring semantics, and implementation constraints.
