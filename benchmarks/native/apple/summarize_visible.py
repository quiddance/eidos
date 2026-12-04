"""Summarize callback, work and optional own-window composition timestamps."""
import argparse
import json
import math
from pathlib import Path


def percentile(values, quantile):
    return sorted(values)[math.ceil(len(values) * quantile) - 1] if values else None


def summarize(result):
    period = 1e9 / result['requested_frame_rate']
    capture = result.get('composition_capture')
    times, markers, scale = [], {}, 1
    if capture:
        assert not capture['errors'] and capture['omitted_metadata_samples'] == 0
        times = sorted({row['display_mach_time'] for row in capture['samples']
                        if row['status'] == 0 and 'display_mach_time' in row})
        assert times, 'No complete own-window composition timestamps'
        markers = {row['name']: row['mach_time'] for row in capture['markers']}
        scale = capture['mach_timebase_numer'] / capture['mach_timebase_denom']
    cases = []
    for case in result['cases']:
        callbacks = case['callbacks']
        intervals = [row['arrival_interval_ns'] for row in callbacks[1:] if row['arrival_interval_ns'] is not None]
        work = [row['update_layout_ns'] for row in callbacks]
        paint = [row['duration_ns'] for row in case['canvas_draw_callbacks']]
        row = dict(
            implementation=case['implementation'], operation=case['operation'],
            callback_count=len(callbacks), callback_interval_count=len(intervals),
            observed_callback_hz=len(intervals) * 1e9 / sum(intervals) if intervals else None,
            callback_interval_p50_ns=percentile(intervals, .5),
            callback_interval_p95_ns=percentile(intervals, .95),
            callback_gaps_above_1_5_requested_period=sum(value > period * 1.5 for value in intervals),
            update_layout_p50_ns=percentile(work, .5), update_layout_p95_ns=percentile(work, .95),
            work_completed_after_target=sum(item['completion_after_target_ns'] > 0 for item in callbacks),
            canvas_draw_count=len(paint), canvas_draw_p95_ns=percentile(paint, .95))
        if capture:
            name = case['implementation'] + ' ' + case['operation']
            begin, end = markers['measurement_begin ' + name], markers['measurement_end ' + name]
            assert end > begin
            selected = [timestamp for timestamp in times if begin <= timestamp < end]
            gaps = [(b - a) * scale for a, b in zip(selected, selected[1:])]
            duration = (end - begin) * scale
            row['window_composition'] = dict(
                complete_unique_timestamps=len(selected), measurement_duration_ns=duration,
                count_per_measurement_second=len(selected) * 1e9 / duration,
                interframe_observed_hz=len(gaps) * 1e9 / sum(gaps) if gaps else None,
                interval_p50_ns=percentile(gaps, .5), interval_p95_ns=percentile(gaps, .95),
                gaps_above_1_5_requested_period=sum(value > period * 1.5 for value in gaps))
        cases.append(row)
    return dict(
        presentation_measured=False,
        scope='Callback cadence excludes the interval leading into the first recorded callback. Callback gaps are not dropped or presented frame counts; canvas callbacks may coalesce updates. Optional composition uses complete unique own-window display timestamps in half-open measurement intervals, not physical scanout or app-state identity. Count/duration includes boundary effects; interframe rate uses adjacent timestamps.',
        cases=cases)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.write_text(json.dumps(summarize(json.loads(args.input.read_text())), indent=2) + '\n')
