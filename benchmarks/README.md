# JSMel benchmark

This optional benchmark evaluates the notation-free prediction core against the
public-domain subset of JSMel (547 monophonic melody sequences).

Dataset source:
- Zenodo record: https://zenodo.org/records/20078158
- DOI: https://doi.org/10.5281/zenodo.20078158
- License: CC BY-NC 4.0
- Dataset paper: Matsunaga et al. (2026), JSMel: A dataset of 960 song melodies
  widely shared in contemporary Japan, Data in Brief, article 112869.

The public JSMel files pair P_<ID>.txt pitch sequences with D_<ID>.txt duration
sequences. Pitches use ABC-style note names with octave suffixes; rests are
written as "rest". Durations are expressed in quarter-note units. The benchmark
converts these paired sequences to exact Rational onsets and durations.

## Reproduce

~~~sh
python3 benchmarks/download_jsmel.py --output-dir /tmp/jsmel
cmake -S . -B build \
  -DBUILD_TESTING=ON \
  -DPREDICTION_BUILD_BENCHMARKS=ON \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
mkdir -p reports
./build/jsmel_benchmark \
  /tmp/jsmel \
  reports/jsmel-benchmark.md \
  reports/jsmel-benchmark.json
~~~

The download script pins Zenodo record version 2 and verifies the published
MD5 checksum of every source archive. The record describes 547 public-domain
melodies, but the currently deposited ZIP files may not contain all 547
complete pitch/duration pairs. The script reports the actual pair count and
missing sides; the benchmark evaluates only complete, parseable pairs and
never fabricates absent data. The melody data stay outside the repository.
Only aggregate metrics are included in the benchmark report.

## Evaluation design

- A deterministic 80/20 split is made by melody ID using FNV-1a modulo 5.
- The 12 most frequent exact duration values are selected from the training
  partition only. The pitch range is also derived from training melodies only.
- Full-model next-event prediction is evaluated prequentially over every test
  melody: bootstrap the first event, predict the next event, then observe it.
- Exact Hit@K checks event type, MIDI pitch, onset, and duration. Candidate
  coverage is reported separately so ranking errors can be distinguished from
  finite-vocabulary limitations.
- Micro, Gravity, and Memory distributions are ranked independently.
- A paired full-static/full-adaptive comparison and one-layer-removed ablations
  use the same deterministic 12-melody test subset.
- Gap/Infill is measured on up to 12 test melodies using one deterministic
  contiguous gap of one to three events per melody and the exact sum of hidden
  durations as the budget.
- The initial operating point is deliberately bounded: 12 pitch candidates,
  128 event candidates, up to 8 durations, 96 retained history events, and an
  8-wide Infill beam. The benchmark report repeats these limits.

No titles, lyrics, scores, or melody data are copied into the report or the
repository. The report contains only aggregate statistics and dataset
attribution. The results are an initial benchmark on one cultural repertoire,
not a universal claim about every musical tradition or polyphonic material.


## Published results

- [2026-12-06 benchmark report](results/2026-12-06-jsmel-benchmark.md)
- [Machine-readable JSON summary](results/2026-12-06-jsmel-benchmark.json)
- [GitHub Actions benchmark run](https://github.com/DrFoxi14/prediction/actions/runs/47691274532)

The benchmark program reads the downloader's jsmel-ingest-summary.json sidecar and reports the Zenodo-declared count, pitch-file count, duration-file count, complete pairs, unmatched file sides, and verified archive count separately.
