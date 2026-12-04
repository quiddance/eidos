# Windows paired jump diagnostic

This supplementary run uses production source `a6f499f112dbacf80b304d58e8b547dde8a5e671`. Independent native and Eidos windows run in one process, alternating which implementation runs first. Each record count has 20 warm-up pairs and 200 recorded pairs. Jumps alternate between quarter and three-quarter indices. Timers cover elapsed update, native application of changes, and layout, excluding paint and presentation.

| Records | Native p95 ms | Eidos p95 ms | Eidos/native |
| ---: | ---: | ---: | ---: |
| 1,000 | 19.626 | 23.573 | 1.201 |
| 100,000 | 26.320 | 27.426 | 1.042 |
| 1,000,000 | 38.482 | 36.108 | 0.938 |

The [raw samples](current-production.json) show substantial timing drift from the canonical run. These ratios do not prove that residual overhead disappeared, and this diagnostic does not replace the canonical report. The [provenance record](provenance.json) identifies source hashes, the original execution launcher hash, and the published reproduction helpers. The process is x64 under Windows ARM64 emulation.

To reproduce, use an x64 MSVC developer shell. Point `Root` at a checkout of the recorded source revision and build its release fixture:

```powershell
cargo build --manifest-path C:/source/eidos/Cargo.toml -p eidos-native-bench --release --target x86_64-pc-windows-msvc
./run.ps1 -Root C:/source/eidos -Library C:/source/eidos/target/x86_64-pc-windows-msvc/release/eidos_native_bench.lib -Output paired.json
```

Run the published [PowerShell helper](run.ps1) from this report directory; it compiles [paired.cpp](paired.cpp) against that checkout. This portable helper replaces the original execution launcher. It is not presented as the exact launcher used for the recorded samples.
