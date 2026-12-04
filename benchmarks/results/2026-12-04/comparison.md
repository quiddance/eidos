# Native update and bitmap comparison

Durations measure elapsed time around UI-thread update/layout or offscreen bitmap replay, including scheduling delays. Frame presentation and refresh-rate guarantees are unverified.

| Platform | Implementation | Workload / operation | Count | p50 ms | p95 ms | p99 ms |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.243 | 0.365 | 0.434 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 1.153 | 1.188 | 1.209 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.163 | 0.309 | 0.328 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 1.572 | 1.658 | 1.700 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.243 | 0.336 | 0.368 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 1.136 | 1.188 | 1.219 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 0.129 | 0.321 | 0.327 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 1.566 | 1.646 | 1.685 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.247 | 0.329 | 0.385 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 1.163 | 1.341 | 1.744 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 0.297 | 0.391 | 0.645 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 1.589 | 1.767 | 2.071 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.942 | 1.024 | 1.105 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 9.034 | 9.336 | 9.463 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 90.377 | 95.015 | 99.278 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.771 | 1.194 | 1.244 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 6.036 | 6.502 | 6.805 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.777 | 2.196 | 2.250 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 9.026 | 9.387 | 9.748 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.790 | 1.186 | 1.257 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 6.319 | 6.559 | 6.663 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 1.324 | 2.311 | 2.538 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 9.011 | 9.794 | 10.723 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.840 | 1.269 | 1.393 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 6.661 | 7.053 | 7.285 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 1.249 | 2.194 | 2.338 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 9.280 | 10.330 | 11.522 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.101 | 1.244 | 1.325 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 100 | 0.028 | 0.042 | 0.047 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 10.935 | 15.031 | 17.305 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 1000 | 0.295 | 0.381 | 0.628 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 106.095 | 115.343 | 124.928 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 10000 | 2.263 | 2.429 | 2.773 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 1.354 | 1.681 | 1.838 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 5.697 | 6.792 | 7.203 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 0.971 | 1.148 | 1.288 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 2.822 | 3.220 | 3.662 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 1.315 | 1.789 | 2.416 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 5.457 | 6.062 | 6.446 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 0.948 | 1.077 | 1.213 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 2.780 | 3.046 | 3.193 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 1.298 | 1.614 | 1.796 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 5.407 | 7.548 | 8.189 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 0.823 | 1.099 | 1.207 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 2.824 | 3.468 | 3.639 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.320 | 2.026 | 2.829 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.083 | 12.756 | 14.483 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 112.047 | 151.231 | 200.657 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 2.969 | 3.812 | 3.927 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 19.423 | 21.458 | 23.088 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 1.908 | 3.049 | 3.341 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 9.393 | 11.348 | 12.886 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 2.885 | 3.741 | 3.933 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 19.588 | 22.043 | 23.155 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 2.033 | 2.925 | 3.020 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 9.265 | 9.809 | 10.236 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 3.236 | 5.254 | 6.075 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 19.769 | 22.673 | 27.151 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 2.631 | 2.976 | 4.530 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 9.300 | 9.930 | 10.285 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.645 | 1.752 | 1.934 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 100 | 0.064 | 0.087 | 0.102 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 13.094 | 17.052 | 17.981 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 1000 | 0.636 | 0.847 | 0.964 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 130.528 | 143.401 | 163.314 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 10000 | 8.251 | 9.147 | 9.962 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.204 | 0.293 | 0.322 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.774 | 1.177 | 1.266 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.035 | 0.071 | 0.078 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.126 | 0.151 | 0.161 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.210 | 0.310 | 0.943 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.746 | 1.698 | 1.806 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.037 | 0.069 | 0.073 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.137 | 0.151 | 0.180 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.200 | 0.298 | 1.581 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.759 | 2.670 | 2.794 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.052 | 0.072 | 0.108 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.110 | 0.149 | 0.172 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.312 | 1.362 | 1.386 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 12.939 | 13.324 | 13.680 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 129.640 | 133.212 | 135.321 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.369 | 0.536 | 3.022 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.679 | 4.905 | 5.614 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.130 | 0.205 | 0.248 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.795 | 0.855 | 0.910 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.380 | 0.516 | 4.060 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 1.635 | 5.666 | 6.122 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.132 | 0.202 | 0.280 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.793 | 0.878 | 0.934 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.374 | 0.523 | 5.224 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 1.615 | 6.521 | 7.052 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.112 | 0.200 | 0.262 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.793 | 0.862 | 0.908 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.269 | 1.324 | 1.415 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.303 | 0.315 | 0.335 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 12.638 | 12.963 | 13.239 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 3.039 | 3.134 | 3.176 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 125.714 | 140.330 | 155.163 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 31.570 | 32.564 | 32.930 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.140 | 0.198 | 0.206 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.382 | 0.414 | 0.501 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.095 | 0.115 | 0.117 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.078 | 0.120 | 0.123 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.143 | 0.200 | 0.206 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.366 | 0.422 | 0.460 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.109 | 0.119 | 0.124 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.086 | 0.131 | 0.149 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.145 | 0.207 | 0.213 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.370 | 0.422 | 0.460 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.088 | 0.117 | 0.136 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.080 | 0.123 | 0.143 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.214 | 1.252 | 1.284 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.861 | 12.285 | 12.761 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 119.371 | 122.911 | 123.826 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.240 | 0.316 | 0.382 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.273 | 1.424 | 1.532 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.185 | 0.206 | 0.227 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.159 | 0.270 | 0.314 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.229 | 0.300 | 0.322 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 1.280 | 1.421 | 1.486 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.170 | 0.196 | 0.213 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.137 | 0.266 | 0.290 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.234 | 0.306 | 0.356 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 1.279 | 1.439 | 1.503 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.182 | 0.201 | 0.235 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.125 | 0.269 | 0.297 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.177 | 1.526 | 1.594 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.168 | 0.180 | 0.200 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 12.505 | 13.919 | 14.404 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 1.769 | 2.124 | 2.240 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 126.190 | 129.779 | 131.158 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 18.894 | 19.778 | 20.067 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.141 | 0.204 | 0.212 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.357 | 0.406 | 0.429 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.109 | 0.115 | 0.135 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.080 | 0.125 | 0.150 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.141 | 0.200 | 0.212 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.361 | 0.422 | 0.446 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.109 | 0.116 | 0.129 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.078 | 0.125 | 0.151 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.141 | 0.203 | 0.239 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.373 | 0.436 | 0.489 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.110 | 0.117 | 0.125 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.080 | 0.129 | 0.143 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.562 | 1.885 | 1.998 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 15.996 | 16.562 | 16.829 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 157.258 | 161.670 | 171.702 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.236 | 0.315 | 0.341 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.287 | 1.435 | 1.489 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.192 | 0.213 | 0.242 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.125 | 0.266 | 0.272 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.238 | 0.318 | 0.342 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 1.264 | 1.382 | 1.425 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.168 | 0.202 | 0.235 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.150 | 0.273 | 0.295 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.231 | 0.309 | 0.322 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 1.280 | 1.376 | 1.439 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.170 | 0.201 | 0.226 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.145 | 0.261 | 0.280 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.509 | 1.780 | 1.896 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.171 | 0.179 | 0.199 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 15.820 | 16.110 | 16.298 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 1.698 | 1.766 | 1.797 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 155.585 | 161.006 | 185.505 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 18.510 | 19.409 | 19.703 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 1000 | 0.152 | 0.355 | 0.638 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 1000 | 0.979 | 2.148 | 5.349 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 1000 | 0.112 | 0.316 | 0.508 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 1000 | 0.396 | 0.707 | 1.075 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 100000 | 0.129 | 0.299 | 0.405 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 100000 | 0.715 | 1.167 | 1.315 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 100000 | 0.089 | 0.126 | 0.318 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 100000 | 0.335 | 0.603 | 0.747 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 1000000 | 0.102 | 0.156 | 0.217 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 1000000 | 0.525 | 0.648 | 0.835 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 1000000 | 0.082 | 0.113 | 0.149 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 1000000 | 0.295 | 0.405 | 0.573 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.466 | 0.534 | 0.621 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 4.219 | 4.404 | 4.517 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 41.993 | 48.270 | 56.978 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 1000 | 0.202 | 0.319 | 0.457 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 1000 | 1.133 | 1.742 | 1.990 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 1000 | 0.098 | 0.146 | 0.246 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 1000 | 0.321 | 0.479 | 0.715 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 100000 | 0.177 | 0.339 | 0.663 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 100000 | 1.188 | 1.833 | 2.108 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 100000 | 0.099 | 0.113 | 0.142 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 100000 | 0.344 | 0.548 | 0.915 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 1000000 | 0.183 | 0.380 | 0.698 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 1000000 | 1.185 | 1.863 | 2.112 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 1000000 | 0.101 | 0.164 | 0.231 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 1000000 | 0.327 | 0.481 | 0.789 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.469 | 0.545 | 0.715 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 100 | 0.024 | 0.060 | 0.111 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 4.268 | 4.510 | 4.943 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 1000 | 0.214 | 0.483 | 0.592 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 42.205 | 45.896 | 51.938 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 10000 | 3.515 | 4.442 | 4.712 |

Ratios below are Eidos divided by native; above 1 means Eidos took longer. Only matching environment metadata and workloads are compared.

| Platform | Workload / operation | Count | p50 ratio | p95 ratio | p99 ratio |
| --- | --- | ---: | ---: | ---: | ---: |
| linux | list / forward (native_view_update_cpu) | 1000 | 3.169× | 3.275× | 2.865× |
| linux | list / jump (native_view_update_cpu) | 1000 | 5.236× | 5.473× | 5.628× |
| linux | list / expand (native_view_update_cpu) | 1000 | 4.777× | 7.110× | 6.852× |
| linux | list / resize (native_view_update_cpu) | 1000 | 5.742× | 5.663× | 5.734× |
| linux | list / forward (native_view_update_cpu) | 100000 | 3.253× | 3.532× | 3.414× |
| linux | list / jump (native_view_update_cpu) | 100000 | 5.564× | 5.519× | 5.465× |
| linux | list / expand (native_view_update_cpu) | 100000 | 10.280× | 7.188× | 7.752× |
| linux | list / resize (native_view_update_cpu) | 100000 | 5.754× | 5.952× | 6.363× |
| linux | list / forward (native_view_update_cpu) | 1000000 | 3.405× | 3.852× | 3.614× |
| linux | list / jump (native_view_update_cpu) | 1000000 | 5.728× | 5.260× | 4.177× |
| linux | list / expand (native_view_update_cpu) | 1000000 | 4.200× | 5.615× | 3.625× |
| linux | list / resize (native_view_update_cpu) | 1000000 | 5.840× | 5.847× | 5.564× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.169× | 1.215× | 1.199× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.210× | 1.610× | 1.829× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.174× | 1.214× | 1.258× |
| windows | list / forward (native_view_update_cpu) | 1000 | 2.193× | 2.267× | 2.137× |
| windows | list / jump (native_view_update_cpu) | 1000 | 3.409× | 3.159× | 3.205× |
| windows | list / expand (native_view_update_cpu) | 1000 | 1.965× | 2.655× | 2.594× |
| windows | list / resize (native_view_update_cpu) | 1000 | 3.329× | 3.525× | 3.518× |
| windows | list / forward (native_view_update_cpu) | 100000 | 2.194× | 2.091× | 1.628× |
| windows | list / jump (native_view_update_cpu) | 100000 | 3.589× | 3.636× | 3.592× |
| windows | list / expand (native_view_update_cpu) | 100000 | 2.143× | 2.716× | 2.489× |
| windows | list / resize (native_view_update_cpu) | 100000 | 3.333× | 3.220× | 3.206× |
| windows | list / forward (native_view_update_cpu) | 1000000 | 2.493× | 3.255× | 3.383× |
| windows | list / jump (native_view_update_cpu) | 1000000 | 3.656× | 3.004× | 3.316× |
| windows | list / expand (native_view_update_cpu) | 1000000 | 3.199× | 2.708× | 3.753× |
| windows | list / resize (native_view_update_cpu) | 1000000 | 3.294× | 2.863× | 2.826× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.247× | 0.865× | 0.684× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.181× | 1.337× | 1.242× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.165× | 0.948× | 0.814× |
| macos | list / forward (native_view_update_cpu) | 1000 | 1.813× | 1.830× | 9.372× |
| macos | list / jump (native_view_update_cpu) | 1000 | 2.170× | 4.167× | 4.435× |
| macos | list / expand (native_view_update_cpu) | 1000 | 3.663× | 2.898× | 3.190× |
| macos | list / resize (native_view_update_cpu) | 1000 | 6.311× | 5.670× | 5.643× |
| macos | list / forward (native_view_update_cpu) | 100000 | 1.804× | 1.663× | 4.305× |
| macos | list / jump (native_view_update_cpu) | 100000 | 2.192× | 3.336× | 3.389× |
| macos | list / expand (native_view_update_cpu) | 100000 | 3.513× | 2.947× | 3.824× |
| macos | list / resize (native_view_update_cpu) | 100000 | 5.800× | 5.809× | 5.180× |
| macos | list / forward (native_view_update_cpu) | 1000000 | 1.873× | 1.755× | 3.305× |
| macos | list / jump (native_view_update_cpu) | 1000000 | 2.127× | 2.442× | 2.524× |
| macos | list / expand (native_view_update_cpu) | 1000000 | 2.147× | 2.787× | 2.432× |
| macos | list / resize (native_view_update_cpu) | 1000000 | 7.213× | 5.794× | 5.267× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.967× | 0.972× | 1.020× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.977× | 0.973× | 0.968× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 0.970× | 1.053× | 1.147× |
| ios | list / forward (native_view_update_cpu) | 1000 | 1.714× | 1.594× | 1.856× |
| ios | list / jump (native_view_update_cpu) | 1000 | 3.334× | 3.437× | 3.060× |
| ios | list / expand (native_view_update_cpu) | 1000 | 1.937× | 1.793× | 1.948× |
| ios | list / resize (native_view_update_cpu) | 1000 | 2.027× | 2.247× | 2.545× |
| ios | list / forward (native_view_update_cpu) | 100000 | 1.605× | 1.504× | 1.566× |
| ios | list / jump (native_view_update_cpu) | 100000 | 3.495× | 3.369× | 3.231× |
| ios | list / expand (native_view_update_cpu) | 100000 | 1.555× | 1.655× | 1.713× |
| ios | list / resize (native_view_update_cpu) | 100000 | 1.587× | 2.028× | 1.941× |
| ios | list / forward (native_view_update_cpu) | 1000000 | 1.619× | 1.478× | 1.672× |
| ios | list / jump (native_view_update_cpu) | 1000000 | 3.460× | 3.411× | 3.266× |
| ios | list / expand (native_view_update_cpu) | 1000000 | 2.075× | 1.727× | 1.726× |
| ios | list / resize (native_view_update_cpu) | 1000000 | 1.563× | 2.182× | 2.071× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.970× | 1.219× | 1.242× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.054× | 1.133× | 1.129× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.057× | 1.056× | 1.059× |
| ipados | list / forward (native_view_update_cpu) | 1000 | 1.672× | 1.548× | 1.605× |
| ipados | list / jump (native_view_update_cpu) | 1000 | 3.603× | 3.532× | 3.474× |
| ipados | list / expand (native_view_update_cpu) | 1000 | 1.758× | 1.855× | 1.791× |
| ipados | list / resize (native_view_update_cpu) | 1000 | 1.558× | 2.116× | 1.807× |
| ipados | list / forward (native_view_update_cpu) | 100000 | 1.689× | 1.589× | 1.613× |
| ipados | list / jump (native_view_update_cpu) | 100000 | 3.496× | 3.271× | 3.193× |
| ipados | list / expand (native_view_update_cpu) | 100000 | 1.535× | 1.736× | 1.816× |
| ipados | list / resize (native_view_update_cpu) | 100000 | 1.919× | 2.174× | 1.961× |
| ipados | list / forward (native_view_update_cpu) | 1000000 | 1.640× | 1.524× | 1.346× |
| ipados | list / jump (native_view_update_cpu) | 1000000 | 3.434× | 3.155× | 2.943× |
| ipados | list / expand (native_view_update_cpu) | 1000000 | 1.540× | 1.723× | 1.814× |
| ipados | list / resize (native_view_update_cpu) | 1000000 | 1.805× | 2.025× | 1.951× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.966× | 0.944× | 0.949× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.989× | 0.973× | 0.968× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 0.989× | 0.996× | 1.080× |
| android | list / forward (native_view_update_cpu) | 1000 | 1.333× | 0.898× | 0.717× |
| android | list / jump (native_view_update_cpu) | 1000 | 1.157× | 0.811× | 0.372× |
| android | list / expand (native_view_update_cpu) | 1000 | 0.872× | 0.461× | 0.484× |
| android | list / resize (native_view_update_cpu) | 1000 | 0.809× | 0.678× | 0.665× |
| android | list / forward (native_view_update_cpu) | 100000 | 1.371× | 1.133× | 1.638× |
| android | list / jump (native_view_update_cpu) | 100000 | 1.662× | 1.571× | 1.602× |
| android | list / expand (native_view_update_cpu) | 100000 | 1.110× | 0.891× | 0.445× |
| android | list / resize (native_view_update_cpu) | 100000 | 1.027× | 0.910× | 1.226× |
| android | list / forward (native_view_update_cpu) | 1000000 | 1.804× | 2.439× | 3.211× |
| android | list / jump (native_view_update_cpu) | 1000000 | 2.256× | 2.876× | 2.528× |
| android | list / expand (native_view_update_cpu) | 1000000 | 1.239× | 1.457× | 1.547× |
| android | list / resize (native_view_update_cpu) | 1000000 | 1.110× | 1.188× | 1.377× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.006× | 1.021× | 1.152× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.012× | 1.024× | 1.094× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.005× | 0.951× | 0.912× |
