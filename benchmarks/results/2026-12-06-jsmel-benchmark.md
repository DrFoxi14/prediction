# JSMel benchmark results — 2026-12-06

## Executive summary

The notation-free prediction core was evaluated on 544 complete symbolic melody sequences from the public-domain JSMel subset. The deterministic test fold contained 111 melodies and 7,592 events. After using each melody's first event to bootstrap the engine, 7,481 next-event predictions were scored.

| Main metric | Result |
|---|---:|
| Candidate coverage | 96.39% |
| Exact event Hit@1 | 10.29% |
| Exact event Hit@5 | 24.06% |
| MRR@5 | 0.1500 |
| Pitch Hit@1 | 21.08% |
| Pitch Hit@5 | 32.31% |
| Duration Hit@1 | 50.10% |

**Main finding:** the candidate generator usually includes the actual event, but ranking is the larger weakness. Memory is the strongest individual layer on this repertoire. Online adaptation produced a small positive difference in the paired 12-melody comparison, not a large improvement.

## Provenance and reproducibility

- Dataset: JSMel public-domain melody subset, Zenodo record 20078158, version 2.
- DOI: https://doi.org/10.5281/zenodo.20078158
- Dataset license: CC BY-NC 4.0. The evaluation uses only the released public-domain melody subset.
- Benchmark implementation commit: 3b85ce2a11e1b4d252cafa6ba565ad83900459ca.
- GitHub Actions benchmark run: https://github.com/DrFoxi14/prediction/actions/runs/47691783704
- Run result: success. Release build and both CTest executables passed; all 17 source ZIP archives passed their published MD5 checksums and ZIP integrity checks.
- Full-model inference: no MeterHint or HarmonicHint; the first event of each melody bootstraps the engine, then each event is predicted before it is observed.
- Data split: deterministic 80/20 split by melody ID using FNV-1a modulo 5, fold 0 held out for testing. Candidate vocabulary and pitch range are derived from training melodies only.

The report contains aggregate metrics only. Raw JSMel archives and extracted melody data are not stored in this repository.

## Corpus inventory

Zenodo describes 547 public-domain melodies. The pinned source archives contain fewer complete pairs; only records actually present and parseable were used.

| Inventory item | Count |
|---|---:|
| Melodies described by the Zenodo record | 547 |
| Pitch sequence files in the 17 verified ZIP archives | 545 |
| Duration sequence files in the 17 verified ZIP archives | 545 |
| Complete pitch/duration filename pairs available | 544 |
| Complete pairs parsed by the benchmark | 544 |
| Pitch files without a matching duration file | 1 |
| Duration files without a matching pitch file | 1 |
| Record-to-complete-pair shortfall | 3 |

The one unmatched pitch file and one unmatched duration file are separate incomplete pairs. The remaining one-record shortfall means a third declared melody is not represented by either file in the deposited archives. No missing melody was synthesized or inferred.

| Split statistic | Training | Test |
|---|---:|---:|
| Complete melodies | 433 | 111 |
| Events | 28,779 | 7,592 |

## Benchmark operating point

This is a bounded operating point chosen to keep the run practical, not the predictor's maximum-capacity configuration.

| Parameter | Value |
|---|---:|
| Top-K returned | 5 |
| Pitch candidates | up to 12 |
| Event candidates | up to 128 |
| Duration vocabulary | 8 most frequent exact values from training |
| Pitch range | MIDI 55–79 from training |
| Candidate pitch window | ±12 semitones from the last sounding pitch |
| Retained history / maximum motif order | 96 events / 4 |
| Frozen-weight ablation sample | 12 test melodies |
| Infill sample | 12 test melodies |
| Infill beam / candidates per expansion | 8 / 8 |

Training-derived duration vocabulary, in quarter-note beats: 1/2, 1, 1/4, 3/4, 3/2, 2, 333/1000, 3.

## Prequential next-event prediction

Each of the 111 held-out melodies was evaluated in sequence. The first event bootstrapped the model; the following events were predicted one at a time before being observed.

Exact event matching requires agreement on event type, MIDI pitch for Notes, exact onset, and exact duration. Candidate coverage is reported separately so that vocabulary limitations are not confused with ranking errors.

| Model | Predictions | Candidate coverage | Exact Hit@1 | Exact Hit@5 | MRR@5 | Pitch Hit@1 | Pitch Hit@5 | Duration Hit@1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Full model, online adaptation | 7,481 | 96.39% | 10.29% | 24.06% | 0.1500 | 21.08% | 32.31% | 50.10% |

Candidate coverage of 96.39% means that the exact event was present somewhere in the generated candidate vocabulary for most prediction steps. Exact Hit@5 of 24.06% shows that the actual event was nevertheless ranked in the first five positions for only about one quarter of steps. Ranking quality, rather than candidate availability alone, is therefore a major bottleneck.

## Individual layer ranking

Each layer's probability distribution was ranked independently over the same finite candidate set. NLL is mean negative log likelihood; events absent from a layer's candidate distribution receive the benchmark's fixed probability floor.

| Layer | Predictions | Coverage | Hit@1 | Hit@5 | MRR | NLL |
|---|---:|---:|---:|---:|---:|---:|
| Micro | 7,481 | 96.39% | 2.73% | 9.84% | 0.0761 | 5.6760 |
| Gravity | 7,481 | 96.39% | 6.32% | 8.30% | 0.1032 | 5.3206 |
| Memory | 7,481 | 96.39% | 23.63% | 32.88% | 0.3068 | 5.1404 |

Memory is the strongest individual layer by a substantial margin on this symbolic monophonic repertoire. This does not imply that it will dominate on polyphonic music or in other musical traditions.

## Paired adaptation test and layer ablation

All variants in this section were evaluated on the same deterministic subset of 12 test melodies (940 prediction steps), with the same candidate vocabulary.

The paired comparison isolates online adaptation: full-static freezes weights; full-adaptive-subset uses the normal online adaptation path.

| Variant | Predictions | Candidate coverage | Exact Hit@1 | Exact Hit@5 | MRR@5 | Pitch Hit@1 | Pitch Hit@5 | Duration Hit@1 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Full static | 940 | 93.40% | 11.91% | 24.26% | 0.1612 | 23.48% | 33.10% | 51.38% |
| Full adaptive | 940 | 93.40% | 12.02% | 24.36% | 0.1622 | 23.48% | 33.33% | 51.38% |
| No Micro | 940 | 93.40% | 10.00% | 24.15% | 0.1535 | 20.62% | 28.29% | 32.13% |
| No Gravity | 940 | 93.40% | 9.79% | 21.28% | 0.1407 | 18.67% | 31.62% | 52.66% |
| No Memory | 940 | 93.40% | 7.98% | 17.77% | 0.1125 | 18.79% | 32.53% | 52.13% |

### What this says

- The adaptive variant produced one additional exact Hit@1 and one additional exact Hit@5 compared with the static variant on this 940-step sample. Both changes are about +0.11 percentage points. This is a small positive result, not strong evidence that the current adaptation rule materially improves performance.
- Removing Memory caused the largest deterioration: Hit@5 fell from 24.26% to 17.77% (−6.49 percentage points). Memory is the clearest contributor in this ablation.
- Removing Gravity reduced Hit@5 by 2.98 percentage points. Removing Micro barely changed exact Hit@5 in this sample, though it lowered pitch and duration submetrics.
- These ablations are one deterministic 12-song sample, not a confidence-interval or statistical-significance study. The small adaptation difference could be sample noise.

## Gap / Infill

One deterministic contiguous gap of one to three events was hidden in each of 12 selected test melodies. The exact sum of hidden event durations was passed as the hard duration budget.

| Metric | Result |
|---|---:|
| Gap attempts | 12 |
| Exact duration budget completed | 12/12 (100%) |
| Exact hidden sequence at rank 1 | 1/12 (8.33%) |
| Exact hidden sequence in Top-5 | 2/12 (16.67%) |
| Hidden events in total | 21 |
| Search reached a configured pruning cap | 12/12 (100%) |

All returned completions satisfied the requested duration budget. However, the search was truncated by its explicit candidate/beam limits in every attempt. Consequently, these sequence Hit@K figures describe the bounded search configuration, not exhaustive optimal search. Exact reconstruction remains weak in this small sample.

## Limitations and next work

1. **Ranking is the primary next target.** Candidate coverage is high, but Memory does most of the useful ranking work. Improve the Micro and Gravity calibration and test whether a better calibrated combination can beat Memory alone.
2. **Adaptation needs a stronger evaluation.** The paired test showed only a one-hit improvement. Run repeated deterministic folds or bootstrap confidence intervals before treating online adaptation as useful.
3. **Infill needs search work.** Exact duration constraints are satisfied, but every gap search hit a pruning cap and exact sequence Hit@5 was only 2/12. Improve branch ordering, boundary scoring and diversity; measure quality versus beam budget.
4. **Corpus limitation.** This is symbolic monophonic melody data. It does not evaluate audio transcription, polyphonic piano or complex orchestral textures.
5. **Dataset limitation.** The record describes 547 melodies, while the verified archived files yield only 544 complete pitch/duration pairs. The benchmark transparently uses the 544 pairs available.
6. **Statistical limitation.** One deterministic 80/20 split and a 12-song ablation/infill sample are an initial diagnostic, not a comprehensive generalization study.

## Dataset citation

Matsunaga, Rie; Ishimoto, Taichi; Hartono, Pitoyo; Abe, Jun-ichi. JSMel: Public-domain melody subset, version 2. Zenodo, record 20078158. https://doi.org/10.5281/zenodo.20078158

Dataset paper: Matsunaga et al. (2026), JSMel: A dataset of 960 song melodies widely shared in contemporary Japan, Data in Brief, article 112869.

Benchmark implementation commit: 3b85ce2a11e1b4d252cafa6ba565ad83900459ca  
Benchmark workflow run: https://github.com/DrFoxi14/prediction/actions/runs/47691783704  
Benchmark completed: 2026-12-06 19:30:58 UTC
