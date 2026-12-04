# Native comparison fixture

This application supplies the Eidos side of the native benchmark workloads through ordinary `Ui`, virtual-list, and canvas APIs. Native harnesses select a workload before creating the app, then use the normal command, measurement, and layout bridge.

`eidos_bench_config(kind, count)` selects a variable-height list (`kind = 0`) or drawing (`kind = 1`). It returns 1 on success. Call it on the thread that creates the app.

`eidos_bench_action(op, value)` changes the live fixture:

| Operation | Value |
| --- | --- |
| 0 | Record or drawing-group count |
| 1 | Visible record index to scroll to |
| 2 | Record index whose expanded state is toggled |
| 3 | List width, 240 or 360 logical points |
| 4 | Drawing phase; translation is phase modulo 2 |
| 5 | Empty drawing at 1; restore the scene at 0 |

After each action, apply updates and layout until the bridge is quiet. The list viewport is 360 × 480, with font size 14, padding 4, zero gap, and two overscan rows. Drawing uses an 800 × 600 view box. The fixture contains no timing labels or extra controls that would change those workloads.

Native reports distinguish update/layout work from bitmap replay and actual frame presentation. CPU or offscreen measurements do not establish a refresh-rate guarantee.
