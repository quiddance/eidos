# Native update and bitmap comparison

Durations measure elapsed time around UI-thread update/layout or offscreen bitmap replay, including scheduling delays. Frame presentation and refresh-rate guarantees are unverified.

| Platform | Implementation | Workload / operation | Count | p50 ms | p95 ms | p99 ms |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.146 | 0.209 | 0.241 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 0.306 | 0.331 | 0.397 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.162 | 0.220 | 0.319 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 0.032 | 0.074 | 0.079 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.143 | 0.214 | 0.232 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 0.306 | 0.344 | 0.477 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 0.066 | 0.171 | 0.180 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 0.035 | 0.075 | 0.099 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.146 | 0.209 | 0.221 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 0.306 | 0.342 | 0.377 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 0.097 | 0.181 | 0.241 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 0.046 | 0.079 | 0.106 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.949 | 1.029 | 1.091 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 9.235 | 11.700 | 12.816 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 92.499 | 122.400 | 130.714 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.197 | 0.364 | 0.427 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 1.350 | 1.580 | 1.790 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.187 | 0.249 | 0.351 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 0.106 | 0.137 | 0.173 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.192 | 0.275 | 0.323 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 1.420 | 2.124 | 2.348 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 0.190 | 0.331 | 0.533 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 0.085 | 0.126 | 0.138 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.191 | 0.267 | 0.299 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 1.275 | 1.420 | 1.544 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 0.191 | 0.260 | 0.414 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 0.155 | 0.332 | 0.623 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.020 | 1.267 | 1.732 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 100 | 0.033 | 0.061 | 0.087 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 9.497 | 9.822 | 10.127 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 1000 | 0.260 | 0.319 | 0.342 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 94.476 | 98.969 | 101.236 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 10000 | 2.314 | 2.416 | 2.500 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 1.461 | 1.897 | 2.140 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 6.044 | 7.523 | 9.090 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 1.065 | 2.048 | 2.950 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 2.825 | 3.135 | 4.872 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 1.379 | 1.686 | 1.899 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 5.736 | 6.233 | 6.428 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 0.807 | 1.115 | 1.179 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 2.798 | 3.101 | 3.623 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 1.468 | 2.245 | 2.674 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 5.822 | 7.337 | 8.318 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 1.013 | 1.481 | 2.098 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 2.802 | 3.082 | 3.223 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.296 | 1.453 | 1.594 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.250 | 15.144 | 16.077 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 109.876 | 118.494 | 143.269 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 1.691 | 2.057 | 2.177 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 6.698 | 8.864 | 9.802 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 0.692 | 0.823 | 0.955 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 1.553 | 1.841 | 1.952 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 1.604 | 1.952 | 2.109 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 6.666 | 7.727 | 9.530 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 0.656 | 0.845 | 0.971 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 1.491 | 1.736 | 1.909 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 1.699 | 2.502 | 3.134 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 6.688 | 7.801 | 9.140 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 0.669 | 0.864 | 1.008 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 1.561 | 2.154 | 2.760 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.484 | 1.683 | 1.795 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 100 | 0.070 | 0.101 | 0.150 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.513 | 13.503 | 15.398 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 1000 | 0.718 | 0.953 | 1.087 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 112.870 | 122.941 | 140.822 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 10000 | 8.599 | 9.564 | 11.520 |

Ratios below are Eidos divided by native; above 1 means Eidos took longer. Only matching environment metadata and workloads are compared.

| Platform | Workload / operation | Count | p50 ratio | p95 ratio | p99 ratio |
| --- | --- | ---: | ---: | ---: | ---: |
| linux | list / forward (native_view_update_cpu) | 1000 | 1.354× | 1.738× | 1.772× |
| linux | list / jump (native_view_update_cpu) | 1000 | 4.405× | 4.778× | 4.514× |
| linux | list / expand (native_view_update_cpu) | 1000 | 1.156× | 1.133× | 1.100× |
| linux | list / resize (native_view_update_cpu) | 1000 | 3.283× | 1.845× | 2.182× |
| linux | list / forward (native_view_update_cpu) | 100000 | 1.340× | 1.283× | 1.391× |
| linux | list / jump (native_view_update_cpu) | 100000 | 4.636× | 6.171× | 4.925× |
| linux | list / expand (native_view_update_cpu) | 100000 | 2.877× | 1.932× | 2.968× |
| linux | list / resize (native_view_update_cpu) | 100000 | 2.449× | 1.677× | 1.402× |
| linux | list / forward (native_view_update_cpu) | 1000000 | 1.301× | 1.279× | 1.355× |
| linux | list / jump (native_view_update_cpu) | 1000000 | 4.165× | 4.155× | 4.095× |
| linux | list / expand (native_view_update_cpu) | 1000000 | 1.974× | 1.435× | 1.721× |
| linux | list / resize (native_view_update_cpu) | 1000000 | 3.361× | 4.231× | 5.846× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.075× | 1.232× | 1.587× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.028× | 0.839× | 0.790× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.021× | 0.809× | 0.774× |
| windows | list / forward (native_view_update_cpu) | 1000 | 1.157× | 1.084× | 1.017× |
| windows | list / jump (native_view_update_cpu) | 1000 | 1.108× | 1.178× | 1.078× |
| windows | list / expand (native_view_update_cpu) | 1000 | 0.649× | 0.402× | 0.324× |
| windows | list / resize (native_view_update_cpu) | 1000 | 0.550× | 0.587× | 0.401× |
| windows | list / forward (native_view_update_cpu) | 100000 | 1.163× | 1.158× | 1.111× |
| windows | list / jump (native_view_update_cpu) | 100000 | 1.162× | 1.240× | 1.483× |
| windows | list / expand (native_view_update_cpu) | 100000 | 0.813× | 0.758× | 0.824× |
| windows | list / resize (native_view_update_cpu) | 100000 | 0.533× | 0.560× | 0.527× |
| windows | list / forward (native_view_update_cpu) | 1000000 | 1.157× | 1.114× | 1.172× |
| windows | list / jump (native_view_update_cpu) | 1000000 | 1.149× | 1.063× | 1.099× |
| windows | list / expand (native_view_update_cpu) | 1000000 | 0.660× | 0.583× | 0.481× |
| windows | list / resize (native_view_update_cpu) | 1000000 | 0.557× | 0.699× | 0.856× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.145× | 1.158× | 1.127× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.023× | 0.892× | 0.958× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.027× | 1.038× | 0.983× |
