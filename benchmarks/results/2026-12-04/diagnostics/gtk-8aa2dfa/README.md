# Earlier GTK resize diagnostic

This diagnostic measures revision `8aa2dfa87a0cba5f5c9911721b235ed258b15fbb`, not the `14c28d5` revision used by the canonical six-platform reports. It is excluded from their aggregate and charts.

The workload resizes a million-record virtual list between widths of 240 and 360, at height 480. A temporary copy of the GTK host records elapsed microsecond totals around bridge calls, native measurement callbacks, frame application, command application, and queue reads. Counters reset after 20 warm-ups and cover 200 updates.

The [recorded diagnostic](linux-instrument-diagnostic.json) contains the method, totals, and derived averages. [Raw output](linux-instrument-raw.txt) contains the instrumented runner's sample stream; [summary output](linux-instrument-summary.txt) contains its counters. The raw stream is a diagnostic text artifact, not a complete canonical JSON report.

Native measurement accounted for 1,633,692 µs of the 1,642,848 µs spent inside layout bridge calls. The bridge total includes those callbacks. Subtracting the nested total leaves 9,156 µs, or 45.78 µs per update on average; this is not an independently measured p95. Timer calls, counters, and microsecond resolution add diagnostic overhead. These figures must not be substituted for current-revision timings. Hardware `perf` sampling was denied by the VM's existing `perf_event_paranoid = 4` setting; no system setting was changed.

The archived [instrumentation script](instrument-linux.py) accepts explicit checkout, generated-host, target-library, and output paths. It reads benchmark source from the recorded Git revision and verifies that the generated GTK host matches that revision. On a Linux GTK 4 desktop, prepare a detached checkout and the matching release library:

```sh
git worktree add --detach /tmp/eidos-gtk-8aa 8aa2dfa87a0cba5f5c9911721b235ed258b15fbb
cd /tmp/eidos-gtk-8aa
export CARGO_TARGET_DIR=/tmp/eidos-rust-target
cargo run -p eidos-cli -- build examples/rust-native-bench/Cargo.toml --target linux --out /tmp/eidos-bench-final
python3 scripts/build.py linux /tmp/eidos-bench-final
```

Then invoke the archived script from the checkout containing this report:

```sh
python3 benchmarks/results/2026-12-04/diagnostics/gtk-8aa2dfa/instrument-linux.py \
  --repository /tmp/eidos-gtk-8aa --generated /tmp/eidos-bench-final \
  --target-dir /tmp/eidos-rust-target --output /tmp/eidos-gtk-diagnostic
```

The script's timing sections match the recorded diagnostic; its path arguments make the archived procedure usable outside the original VM directory layout. Keep its output separate from canonical benchmark reports.
