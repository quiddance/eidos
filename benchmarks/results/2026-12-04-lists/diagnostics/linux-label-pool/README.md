# GTK label-reuse diagnostic

These supplemental measurements investigate native label creation and measurement. They are not part of the clean desktop capture or its sample totals.

`linux-pool-ab/0-old.json`, `1-pool.json`, `2-pool.json`, and `3-old.json` record forward scrolling and jumps in reversed run order. `0-pool.json` is a separate instrumented hit-count run. `linux-pool-measure/` contains the two instrumented timing runs; [measurement-attribution.json](measurement-attribution.json) preserves the native measurement counters printed by those processes. Counters include warm-up and application setup, unlike the 200 recorded duration samples.

The experiment used a 32-label, 64 KiB text budget with exact text and appearance matching. Native widgets were detached, renamed, reparented, and remeasured. GTK size invalidation was necessary for CSS-dependent geometry correctness. A public CSS padding query alone did not fix the stale measurement. The experiment was rejected and is absent from production sources.

The [patch](experiment.patch), headers, and original diagnostic scripts preserve the experiment against the base revision in [provenance.json](provenance.json). The scripts use the Linux guest checkout at `/media/psf/Home/Git/eidos`, generated projects under `/tmp`, and its release static library under `/tmp/eidos-rust-target`. They are archival probe scripts, not the portable benchmark runner. To reproduce the pool, use an isolated checkout of the recorded base revision, apply `experiment.patch`, copy `labels.h` to `backends/linux/`, and copy `check-linux-label-pool.h` to `scripts/`. Generate the native benchmark app and release static library at the paths expected by the archived scripts, then run the probe inside the GTK guest. Reproduction requires those paths or corresponding path edits, GTK development packages, and a running GTK session. Use the repository's normal native benchmark commands for current production comparisons.

Host load varied between these diagnostic runs. Native measurement stayed essentially unchanged with reuse; overlapping tails do not establish a reliable whole-update improvement.
