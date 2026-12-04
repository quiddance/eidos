use eidos::*;
use serde_json::{json, Value};
use std::{cell::Cell, process::Command, rc::Rc, time::Instant};

const SAMPLE_COUNT: usize = 200;
const WARMUP_SAMPLES: usize = 20;

fn suite(args: &[String]) -> Result<&str, String> {
    let mut suite = "reactivity";
    let mut seen_suite = false;
    let mut seen_output = false;
    for pair in args.chunks(2) {
        if pair.len() != 2 {
            return Err(format!("missing value for {}", pair[0]));
        }
        match pair[0].as_str() {
            "--suite" if !seen_suite && matches!(pair[1].as_str(), "reactivity" | "layout") => {
                suite = &pair[1];
                seen_suite = true;
            }
            "--output" if !seen_output && pair[1] == "json" => seen_output = true,
            _ => {
                return Err(format!(
                    "unsupported or duplicate option: {} {}",
                    pair[0], pair[1]
                ))
            }
        }
    }
    Ok(suite)
}
fn summary(samples: &[u64], operations_per_sample: usize) -> Value {
    assert!(!samples.is_empty() && operations_per_sample > 0);
    let mut sorted = samples.to_vec();
    sorted.sort_unstable();
    let per_operation = |ns: u64| ns as f64 / operations_per_sample as f64;
    let percentile =
        |percent: usize| per_operation(sorted[(sorted.len() * percent).div_ceil(100) - 1]);
    json!({
        "unit": "nanoseconds_per_operation",
        "percentile_method": "nearest_rank",
        "mean": samples.iter().map(|v| *v as f64).sum::<f64>() / samples.len() as f64 / operations_per_sample as f64,
        "p50": percentile(50), "p95": percentile(95), "p99": percentile(99),
        "max": per_operation(*sorted.last().unwrap())
    })
}
fn report(workload: Value, samples: Vec<u64>, operations_per_sample: usize) -> Value {
    json!({
        "workload": workload,
        "measurement_kind": "core_duration",
        "sample_count": samples.len(),
        "operations_per_sample": operations_per_sample,
        "warmup_samples": WARMUP_SAMPLES,
        "warmup_operations": WARMUP_SAMPLES * operations_per_sample,
        "raw_sample_unit": "nanoseconds_per_batch",
        "summary_population": if operations_per_sample == 1 { "single_operation_durations" } else { "batch_average_per_operation_durations_not_individual_operation_tails" },
        "summary": summary(&samples, operations_per_sample),
        "raw_samples_ns": samples
    })
}
fn reactivity(count: usize) -> Value {
    let calls = Rc::new(Cell::new(0));
    let mut signals = Vec::new();
    let mut effects = Vec::new();
    for _ in 0..count {
        let value = signal(0u64);
        signals.push(value.clone());
        let calls = calls.clone();
        effects.push(effect(move || {
            value.get();
            calls.set(calls.get() + 1);
        }));
    }
    let operations = 100;
    let mut samples = Vec::new();
    for sample in 0..WARMUP_SAMPLES + SAMPLE_COUNT {
        let start = Instant::now();
        for operation in 0..operations {
            signals[0].set((sample * operations + operation + 1) as u64);
        }
        let elapsed = start.elapsed().as_nanos().try_into().unwrap();
        if sample >= WARMUP_SAMPLES {
            samples.push(elapsed);
        }
    }
    assert_eq!(
        calls.get(),
        count + (WARMUP_SAMPLES + SAMPLE_COUNT) * operations
    );
    report(
        json!({"signal_count":count,"effect_count":effects.len(),"updated_signals_per_operation":1,"effects_run_per_operation":1,"operation":"set_typed_u64_signal_and_run_one_dependent_effect","native_controls":false}),
        samples,
        operations,
    )
}
fn layout(count: usize) -> Value {
    let mut ui = Ui::new("Benchmark", "dev.eidos.benchmark", 300., 600.);
    for id in 1..count {
        ui.text(move || format!("Node {id}")).style(|| Style {
            width: Some(100.),
            height: Some(20.),
            ..Style::default()
        });
    }
    let mut updates = Commands::default();
    assert_eq!(unsafe { eidos_ui_updates(&mut ui, &mut updates) }, 1);
    let mut samples = Vec::new();
    let mut frames = Frames::default();
    for sample in 0..WARMUP_SAMPLES + SAMPLE_COUNT {
        let start = Instant::now();
        let status = unsafe {
            eidos_ui_layout(
                &mut ui,
                300. + (sample % 2) as f32,
                600.,
                None,
                std::ptr::null_mut(),
                &mut frames,
            )
        };
        let elapsed = start.elapsed().as_nanos().try_into().unwrap();
        assert_eq!(status, 1);
        if sample >= WARMUP_SAMPLES {
            samples.push(elapsed);
        }
    }
    report(
        json!({"node_count":count,"container_count":1,"leaf_count":count-1,"leaf_width":100,"leaf_height":20,"available_widths":[300,301],"available_height":600,"operation":"taffy_layout_and_changed_frame_binary_bridge_with_alternating_width","native_measurement_callbacks":false,"native_controls":false}),
        samples,
        1,
    )
}
fn command(program: &str, args: &[&str]) -> Option<String> {
    let output = Command::new(program)
        .args(args)
        .current_dir(env!("CARGO_MANIFEST_DIR"))
        .output()
        .ok()?;
    output
        .status
        .success()
        .then(|| String::from_utf8_lossy(&output.stdout).trim().to_owned())
}
fn run(args: &[String]) -> Result<Value, String> {
    let suite = suite(args)?;
    if cfg!(debug_assertions) {
        return Err(
            "benchmarks require a release build; use eidos bench or cargo run --release".into(),
        );
    }
    let workloads: Vec<_> = [100, 1_000, 10_000]
        .into_iter()
        .map(|count| match suite {
            "reactivity" => reactivity(count),
            _ => layout(count),
        })
        .collect();
    Ok(json!({
        "schema_version": 1, "suite": suite,
        "environment": {
            "os": std::env::consts::OS, "architecture": std::env::consts::ARCH,
            "rustc": command("rustc", &["--version"]),
            "rustc_metadata_source": "current_environment_command",
            "revision": command("git", &["rev-parse", "HEAD"]),
            "working_tree_dirty": command("git", &["status", "--porcelain"]).map(|status| !status.is_empty()),
            "build_mode": "release", "debug_assertions": false
        },
        "measurement_kind": "core_duration",
        "workloads": workloads,
        "frame_presentation": { "status": "unverified", "measurements": null },
        "native_baseline": { "status": "unverified", "measurements": null },
        "refresh_rate_guarantee": null
    }))
}
fn main() {
    match run(&std::env::args().skip(1).collect::<Vec<_>>()) {
        Ok(report) => println!("{}", serde_json::to_string(&report).unwrap()),
        Err(error) => {
            eprintln!("error: {error}");
            std::process::exit(2);
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn summary_reports_batch_average_percentiles() {
        let samples: Vec<_> = (1..=100).rev().map(|v| v * 100).collect();
        let stats = summary(&samples, 100);
        assert_eq!(stats["mean"], 50.5);
        assert_eq!(stats["p50"], 50.0);
        assert_eq!(stats["p95"], 95.0);
        assert_eq!(stats["p99"], 99.0);
        assert_eq!(stats["max"], 100.0);
        assert_eq!(summary(&[7], 1)["p99"], 7.0);
    }
    #[test]
    fn arguments_are_strict() {
        let args = |values: &[&str]| values.iter().map(|v| v.to_string()).collect::<Vec<_>>();
        assert_eq!(suite(&[]).unwrap(), "reactivity");
        assert_eq!(
            suite(&args(&["--output", "json", "--suite", "layout"])).unwrap(),
            "layout"
        );
        for invalid in [
            vec!["--suite"],
            vec!["--suite", "frames"],
            vec!["--output", "xml"],
            vec!["--other", "json"],
            vec!["--suite", "layout", "--suite", "layout"],
        ] {
            assert!(suite(&args(&invalid)).is_err());
        }
    }
}
