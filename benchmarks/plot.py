#!/usr/bin/env python3
"""Export native/Eidos p95 comparisons from aggregate JSON."""
import argparse
import json
from pathlib import Path

PLATFORMS = ('macos', 'ios', 'ipados', 'android', 'linux', 'windows')
LABELS = {'macos': 'macOS · physical host', 'ios': 'iOS · simulator',
          'ipados': 'iPadOS · simulator', 'android': 'Android · emulator',
          'linux': 'Linux ARM64 · Parallels VM',
          'windows': 'Windows ARM64 VM · x64 emulation'}
COLORS = ('#6B7280', '#2563EB')


def pair(report, platform, workload, operation, size):
    rows = [r for r in report['results'] if r['platform'] == platform
            and r['workload'] == workload and r['operation'] == operation
            and r['size'] == size
            and (workload == 'list' or r['measurement_kind'] == 'offscreen_bitmap_replay_cpu')]
    native = [r for r in rows if 'eidos' not in r['implementation'].lower()]
    eidos = [r for r in rows if 'eidos' in r['implementation'].lower()]
    if len(native) != 1 or len(eidos) != 1:
        raise ValueError(f'Missing or ambiguous case: {platform}/{workload}/{operation}/{size}')
    a, b = native[0], eidos[0]
    if not a.get('environment') or a['environment'] != b['environment'] or a['dimensions'] != b['dimensions']:
        raise ValueError(f'Unmatched environment or geometry: {platform}/{operation}/{size}')
    for row in (a, b):
        if row['statistics']['count'] != 200:
            raise ValueError(f'Expected 200 samples: {row["source"]}')
    return a, b


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('aggregate', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    report = json.loads(args.aggregate.read_text())
    if report['schema_version'] != 1 or report['unit'] != 'ns':
        raise ValueError('Expected aggregate schema 1 with nanoseconds')
    present = {row['platform'] for row in report['results']}
    platforms = tuple(p for p in PLATFORMS if p in present)
    if not platforms or present - set(PLATFORMS):
        raise ValueError('Expected known native platforms')
    # Validate every requested case before producing any partial visual report.
    cases = {
        'list': [(op, 1_000_000) for op in ('forward', 'jump', 'expand', 'resize')],
        'drawing': [('replay', count) for count in (100, 1000, 10000)]}
    data = {(workload, platform): [pair(report, platform, workload, op, size)
            for op, size in entries] for workload, entries in cases.items()
            for platform in platforms}
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib.ticker import MaxNLocator
    plt.rcParams.update({'font.family': 'DejaVu Sans', 'font.size': 10,
                         'svg.fonttype': 'none', 'axes.spines.top': False,
                         'axes.spines.right': False})
    args.out.mkdir(parents=True, exist_ok=True)
    for workload, entries in cases.items():
        columns = min(3, len(platforms))
        rows = (len(platforms) + columns - 1) // columns
        fig, axes = plt.subplots(rows, columns, figsize=(16, 5 if rows == 1 else 9), squeeze=False)
        for ax in list(axes.flat)[len(platforms):]:
            ax.set_visible(False)
        title = ('Variable-height list · 1,000,000 records' if workload == 'list'
                 else 'Retained drawing · offscreen bitmap replay')
        for platform, ax in zip(platforms, axes.flat):
            pairs = data[workload, platform]
            maximum = max(r['statistics']['p95_ns'] / 1e6 for p in pairs for r in p)
            for role, label in enumerate(('Handwritten native', 'Eidos')):
                y = [i + (role - .5) * .32 for i in range(len(entries))]
                values = [p[role]['statistics']['p95_ns'] / 1e6 for p in pairs]
                ax.barh(y, values, height=.30, color=COLORS[role], label=label)
                for yy, value in zip(y, values):
                    ax.text(value + maximum * .015, yy, f'{value:.2f}', va='center', fontsize=9)
            ax.set_yticks(range(len(entries)), [op.capitalize() if workload == 'list'
                         else f'{size:,} groups' for op, size in entries])
            ax.invert_yaxis()
            ax.set_xlim(0, maximum * 1.25)
            ax.set_xlabel('p95 elapsed time (ms)')
            ax.set_title(LABELS[platform], loc='left', fontsize=11, weight='bold')
            ax.xaxis.set_major_locator(MaxNLocator(5))
            ax.xaxis.grid(True, alpha=.16)
            ax.set_axisbelow(True)
        handles, labels = axes.flat[0].get_legend_handles_labels()
        fig.legend(handles, labels, loc='upper center', bbox_to_anchor=(.5, .93), ncol=2, frameon=False)
        fig.suptitle(title, fontsize=20, weight='bold', y=.985)
        fig.text(.5, .035, '20 warmups · 200 samples/case · nearest-rank p95 · panel scales vary\n'
                 'Elapsed UI-thread work or bitmap replay, including scheduling delays. Not FPS or presentation latency.\n'
                 'Compare implementations within each environment; VM and simulator results are not physical-device results.',
                 ha='center', fontsize=10, linespacing=1.5)
        fig.tight_layout(rect=(.01, .13, .99, .90), h_pad=3, w_pad=3)
        for extension in ('svg', 'png'):
            fig.savefig(args.out / f'{workload}-p95.{extension}', dpi=180, facecolor='white')
        plt.close(fig)
    manifest = {'input': args.aggregate.as_posix(), 'platform_labels': {p: LABELS[p] for p in platforms},
                'list_records': 1000000, 'list_operations': [x[0] for x in cases['list']],
                'drawing_groups': [x[1] for x in cases['drawing']], 'statistic': 'p95 nearest_rank',
                'unit': 'ms', 'omitted_requested_cases': [], 'presentation_measured': False}
    (args.out / 'chart-metadata.json').write_text(json.dumps(manifest, indent=2) + '\n')


if __name__ == '__main__':
    main()
