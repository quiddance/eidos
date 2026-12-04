# Native update and bitmap comparison

Durations measure elapsed time around UI-thread update/layout or offscreen bitmap replay, including scheduling delays. Frame presentation and refresh-rate guarantees are unverified.

| Platform | Implementation | Workload / operation | Count | p50 ms | p95 ms | p99 ms |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 1000 | 0.273 | 2.736 | 8.258 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 1000 | 1.330 | 7.046 | 14.113 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 1000 | 0.130 | 0.500 | 1.562 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 1000 | 0.609 | 2.741 | 8.760 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 100000 | 0.220 | 0.584 | 0.880 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 100000 | 1.202 | 2.326 | 2.874 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 100000 | 0.132 | 0.330 | 0.585 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 100000 | 0.504 | 1.310 | 1.842 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 1000000 | 0.157 | 0.524 | 1.008 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 1000000 | 1.048 | 2.386 | 2.862 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 1000000 | 0.118 | 0.266 | 0.393 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 1000000 | 0.483 | 1.204 | 1.998 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.743 | 0.978 | 1.110 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 7.312 | 8.951 | 11.045 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 75.922 | 97.123 | 149.855 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 1000 | 0.381 | 1.590 | 2.881 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 1000 | 1.872 | 3.060 | 3.904 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 1000 | 0.173 | 0.508 | 0.734 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 1000 | 0.598 | 1.221 | 1.664 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 100000 | 0.263 | 0.659 | 1.073 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 100000 | 1.726 | 2.958 | 3.395 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 100000 | 0.146 | 0.526 | 0.688 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 100000 | 0.652 | 1.226 | 2.158 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 1000000 | 0.247 | 0.627 | 1.028 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 1000000 | 1.846 | 4.091 | 6.309 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 1000000 | 0.144 | 0.446 | 0.871 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 1000000 | 0.579 | 1.075 | 1.715 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.776 | 1.112 | 1.272 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 100 | 0.035 | 0.138 | 0.626 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 7.578 | 9.015 | 9.913 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 1000 | 0.373 | 1.054 | 1.200 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 75.903 | 96.826 | 134.518 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 10000 | 5.630 | 6.981 | 8.492 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.155 | 0.221 | 0.240 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.438 | 0.500 | 0.611 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.114 | 0.121 | 0.132 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.067 | 0.124 | 0.127 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.160 | 0.225 | 0.245 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.439 | 0.548 | 0.622 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.096 | 0.117 | 0.126 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.079 | 0.120 | 0.139 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.147 | 0.208 | 0.214 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.421 | 0.458 | 0.539 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.103 | 0.118 | 0.126 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.107 | 0.123 | 0.137 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.225 | 1.299 | 1.414 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 12.072 | 13.061 | 13.798 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 120.306 | 128.797 | 131.029 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.263 | 0.364 | 0.411 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.694 | 0.772 | 0.863 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.053 | 0.123 | 0.127 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.194 | 0.226 | 0.273 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.240 | 0.321 | 0.348 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.738 | 0.794 | 0.855 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.059 | 0.134 | 0.137 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.212 | 0.251 | 0.309 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.254 | 0.337 | 0.411 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.689 | 0.742 | 0.802 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.108 | 0.122 | 0.128 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.175 | 0.225 | 0.267 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.229 | 1.305 | 1.372 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.029 | 0.032 | 0.038 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.422 | 12.635 | 13.481 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 0.233 | 0.259 | 0.300 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 128.658 | 142.179 | 145.155 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 2.376 | 2.501 | 2.637 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.236 | 0.338 | 0.397 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.672 | 0.748 | 0.933 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.193 | 0.239 | 0.352 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.132 | 0.209 | 0.255 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.239 | 0.353 | 0.427 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.654 | 0.789 | 0.949 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.111 | 0.209 | 0.210 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.104 | 0.195 | 0.201 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.232 | 0.332 | 0.372 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.667 | 0.740 | 0.936 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.108 | 0.190 | 0.192 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.109 | 0.197 | 0.200 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 2.391 | 2.619 | 2.726 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 24.196 | 27.481 | 29.276 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 242.405 | 273.506 | 285.047 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.434 | 0.567 | 0.610 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.235 | 1.464 | 1.719 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.148 | 0.215 | 0.243 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.357 | 0.431 | 0.624 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.427 | 0.579 | 0.685 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 1.239 | 1.556 | 1.712 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.197 | 0.217 | 0.262 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.321 | 0.367 | 0.370 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.411 | 0.545 | 0.568 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 1.219 | 1.541 | 1.665 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.148 | 0.206 | 0.216 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.357 | 0.387 | 0.449 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 2.267 | 2.417 | 2.488 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.049 | 0.066 | 0.142 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 22.902 | 23.891 | 24.531 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 0.396 | 0.470 | 0.521 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 227.342 | 242.592 | 255.057 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 4.766 | 6.127 | 6.759 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.190 | 0.275 | 0.291 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 1.303 | 1.444 | 1.568 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.198 | 0.372 | 0.442 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 0.119 | 0.129 | 0.148 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.188 | 0.266 | 0.291 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 1.446 | 2.128 | 2.355 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 0.187 | 0.204 | 0.267 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 0.119 | 0.129 | 0.165 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.188 | 0.265 | 0.281 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 1.321 | 1.614 | 2.222 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 0.189 | 0.223 | 0.295 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 0.098 | 0.137 | 0.175 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.986 | 1.290 | 1.756 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 100 | 0.030 | 0.067 | 0.099 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 9.902 | 15.231 | 16.834 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 1000 | 0.321 | 0.499 | 0.652 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 93.782 | 102.342 | 107.201 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 10000 | 2.345 | 2.574 | 2.741 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.146 | 0.220 | 0.308 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 0.301 | 0.321 | 0.348 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.146 | 0.170 | 0.180 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 0.023 | 0.074 | 0.078 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.142 | 0.188 | 0.215 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 0.302 | 0.354 | 0.477 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 0.074 | 0.170 | 0.176 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 0.053 | 0.074 | 0.077 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.142 | 0.211 | 0.220 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 0.302 | 0.328 | 0.343 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 0.079 | 0.170 | 0.185 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 0.035 | 0.074 | 0.079 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.931 | 0.969 | 0.991 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 9.170 | 9.628 | 10.042 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 91.418 | 94.618 | 96.905 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.228 | 0.319 | 0.358 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.006 | 1.169 | 1.204 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.062 | 0.067 | 0.087 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.135 | 0.145 | 0.175 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.232 | 0.324 | 0.353 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.967 | 1.051 | 1.126 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.047 | 0.066 | 0.067 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.137 | 0.151 | 0.210 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.225 | 0.291 | 0.327 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.955 | 1.014 | 1.102 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.051 | 0.064 | 0.065 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.136 | 0.145 | 0.162 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.333 | 1.386 | 1.451 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 13.362 | 13.983 | 14.429 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 133.155 | 138.327 | 141.870 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.272 | 0.343 | 0.390 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.209 | 1.354 | 1.418 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.106 | 0.126 | 0.180 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.277 | 0.325 | 0.376 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.216 | 0.273 | 0.305 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 1.244 | 1.500 | 1.698 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.083 | 0.108 | 0.114 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.278 | 0.314 | 0.366 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.223 | 0.282 | 0.365 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 1.216 | 1.346 | 1.453 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.101 | 0.110 | 0.127 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.275 | 0.294 | 0.322 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.279 | 1.775 | 2.355 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.025 | 0.026 | 0.027 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 12.775 | 16.346 | 19.207 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 0.212 | 0.391 | 0.577 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 125.857 | 138.399 | 145.753 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 2.932 | 3.456 | 3.848 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 1.859 | 2.340 | 2.498 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 7.602 | 8.814 | 9.902 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 0.777 | 1.153 | 1.264 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 1.845 | 2.268 | 2.376 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 1.722 | 2.129 | 2.324 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 7.209 | 8.542 | 9.825 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 0.744 | 1.054 | 1.197 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 1.791 | 2.225 | 2.451 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 1.667 | 2.092 | 2.202 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 7.225 | 9.610 | 11.813 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 0.835 | 1.476 | 2.061 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 1.778 | 2.183 | 2.784 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.514 | 1.882 | 2.399 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 100 | 0.079 | 0.148 | 0.222 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.899 | 14.149 | 15.258 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 1000 | 0.885 | 1.046 | 1.393 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 112.783 | 126.593 | 133.745 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 10000 | 8.661 | 9.884 | 10.686 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 1.423 | 1.877 | 2.012 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 5.938 | 6.897 | 8.494 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 1.025 | 1.230 | 1.528 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 2.792 | 3.106 | 3.682 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 1.327 | 1.802 | 1.964 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 5.931 | 7.126 | 8.208 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 1.014 | 1.636 | 2.138 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 2.824 | 3.356 | 3.977 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 1.410 | 1.911 | 2.481 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 5.817 | 6.425 | 7.690 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 0.993 | 1.410 | 2.072 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 2.747 | 3.091 | 3.247 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.324 | 1.437 | 1.558 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.069 | 11.698 | 12.653 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 109.790 | 121.048 | 129.406 |

Ratios below are Eidos divided by native; above 1 means Eidos took longer. Only matching environment metadata and workloads are compared.

| Platform | Workload / operation | Count | p50 ratio | p95 ratio | p99 ratio |
| --- | --- | ---: | ---: | ---: | ---: |
| android | list / forward (native_view_update_cpu) | 1000 | 1.397× | 0.581× | 0.349× |
| android | list / jump (native_view_update_cpu) | 1000 | 1.408× | 0.434× | 0.277× |
| android | list / expand (native_view_update_cpu) | 1000 | 1.335× | 1.016× | 0.470× |
| android | list / resize (native_view_update_cpu) | 1000 | 0.981× | 0.445× | 0.190× |
| android | list / forward (native_view_update_cpu) | 100000 | 1.199× | 1.128× | 1.218× |
| android | list / jump (native_view_update_cpu) | 100000 | 1.436× | 1.272× | 1.181× |
| android | list / expand (native_view_update_cpu) | 100000 | 1.107× | 1.595× | 1.177× |
| android | list / resize (native_view_update_cpu) | 100000 | 1.293× | 0.936× | 1.172× |
| android | list / forward (native_view_update_cpu) | 1000000 | 1.580× | 1.197× | 1.020× |
| android | list / jump (native_view_update_cpu) | 1000000 | 1.763× | 1.715× | 2.204× |
| android | list / expand (native_view_update_cpu) | 1000000 | 1.218× | 1.673× | 2.218× |
| android | list / resize (native_view_update_cpu) | 1000000 | 1.198× | 0.893× | 0.859× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.045× | 1.136× | 1.146× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.036× | 1.007× | 0.898× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.000× | 0.997× | 0.898× |
| ios | list / forward (native_view_update_cpu) | 1000 | 1.702× | 1.646× | 1.715× |
| ios | list / jump (native_view_update_cpu) | 1000 | 1.585× | 1.544× | 1.412× |
| ios | list / expand (native_view_update_cpu) | 1000 | 0.466× | 1.017× | 0.959× |
| ios | list / resize (native_view_update_cpu) | 1000 | 2.883× | 1.815× | 2.148× |
| ios | list / forward (native_view_update_cpu) | 100000 | 1.500× | 1.428× | 1.421× |
| ios | list / jump (native_view_update_cpu) | 100000 | 1.680× | 1.449× | 1.374× |
| ios | list / expand (native_view_update_cpu) | 100000 | 0.608× | 1.148× | 1.087× |
| ios | list / resize (native_view_update_cpu) | 100000 | 2.680× | 2.088× | 2.233× |
| ios | list / forward (native_view_update_cpu) | 1000000 | 1.731× | 1.624× | 1.922× |
| ios | list / jump (native_view_update_cpu) | 1000000 | 1.636× | 1.619× | 1.489× |
| ios | list / expand (native_view_update_cpu) | 1000000 | 1.051× | 1.031× | 1.014× |
| ios | list / resize (native_view_update_cpu) | 1000000 | 1.633× | 1.832× | 1.945× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.004× | 1.005× | 0.970× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.946× | 0.967× | 0.977× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.069× | 1.104× | 1.108× |
| ipados | list / forward (native_view_update_cpu) | 1000 | 1.840× | 1.679× | 1.536× |
| ipados | list / jump (native_view_update_cpu) | 1000 | 1.838× | 1.958× | 1.842× |
| ipados | list / expand (native_view_update_cpu) | 1000 | 0.771× | 0.903× | 0.690× |
| ipados | list / resize (native_view_update_cpu) | 1000 | 2.701× | 2.066× | 2.447× |
| ipados | list / forward (native_view_update_cpu) | 100000 | 1.789× | 1.639× | 1.604× |
| ipados | list / jump (native_view_update_cpu) | 100000 | 1.894× | 1.974× | 1.803× |
| ipados | list / expand (native_view_update_cpu) | 100000 | 1.777× | 1.036× | 1.249× |
| ipados | list / resize (native_view_update_cpu) | 100000 | 3.077× | 1.885× | 1.846× |
| ipados | list / forward (native_view_update_cpu) | 1000000 | 1.774× | 1.641× | 1.524× |
| ipados | list / jump (native_view_update_cpu) | 1000000 | 1.828× | 2.083× | 1.779× |
| ipados | list / expand (native_view_update_cpu) | 1000000 | 1.373× | 1.086× | 1.121× |
| ipados | list / resize (native_view_update_cpu) | 1000000 | 3.280× | 1.961× | 2.243× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.948× | 0.923× | 0.913× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.947× | 0.869× | 0.838× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 0.938× | 0.887× | 0.895× |
| linux | list / forward (native_view_update_cpu) | 1000 | 1.304× | 1.254× | 0.945× |
| linux | list / jump (native_view_update_cpu) | 1000 | 4.327× | 4.491× | 4.507× |
| linux | list / expand (native_view_update_cpu) | 1000 | 1.357× | 2.194× | 2.452× |
| linux | list / resize (native_view_update_cpu) | 1000 | 5.178× | 1.742× | 1.910× |
| linux | list / forward (native_view_update_cpu) | 100000 | 1.318× | 1.413× | 1.351× |
| linux | list / jump (native_view_update_cpu) | 100000 | 4.787× | 6.018× | 4.933× |
| linux | list / expand (native_view_update_cpu) | 100000 | 2.512× | 1.206× | 1.511× |
| linux | list / resize (native_view_update_cpu) | 100000 | 2.258× | 1.736× | 2.138× |
| linux | list / forward (native_view_update_cpu) | 1000000 | 1.320× | 1.259× | 1.279× |
| linux | list / jump (native_view_update_cpu) | 1000000 | 4.382× | 4.915× | 6.480× |
| linux | list / expand (native_view_update_cpu) | 1000000 | 2.381× | 1.317× | 1.591× |
| linux | list / resize (native_view_update_cpu) | 1000000 | 2.787× | 1.845× | 2.208× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.059× | 1.331× | 1.771× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.080× | 1.582× | 1.676× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.026× | 1.082× | 1.106× |
| macos | list / forward (native_view_update_cpu) | 1000 | 1.193× | 1.073× | 1.090× |
| macos | list / jump (native_view_update_cpu) | 1000 | 1.202× | 1.158× | 1.178× |
| macos | list / expand (native_view_update_cpu) | 1000 | 1.717× | 1.882× | 2.074× |
| macos | list / resize (native_view_update_cpu) | 1000 | 2.062× | 2.237× | 2.150× |
| macos | list / forward (native_view_update_cpu) | 100000 | 0.934× | 0.843× | 0.863× |
| macos | list / jump (native_view_update_cpu) | 100000 | 1.287× | 1.428× | 1.508× |
| macos | list / expand (native_view_update_cpu) | 100000 | 1.770× | 1.646× | 1.694× |
| macos | list / resize (native_view_update_cpu) | 100000 | 2.032× | 2.076× | 1.740× |
| macos | list / forward (native_view_update_cpu) | 1000000 | 0.990× | 0.968× | 1.116× |
| macos | list / jump (native_view_update_cpu) | 1000000 | 1.273× | 1.327× | 1.319× |
| macos | list / expand (native_view_update_cpu) | 1000000 | 1.984× | 1.720× | 1.948× |
| macos | list / resize (native_view_update_cpu) | 1000000 | 2.017× | 2.028× | 1.983× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.959× | 1.281× | 1.624× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.956× | 1.169× | 1.331× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 0.945× | 1.001× | 1.027× |
| windows | list / forward (native_view_update_cpu) | 1000 | 1.306× | 1.247× | 1.242× |
| windows | list / jump (native_view_update_cpu) | 1000 | 1.280× | 1.278× | 1.166× |
| windows | list / expand (native_view_update_cpu) | 1000 | 0.758× | 0.938× | 0.828× |
| windows | list / resize (native_view_update_cpu) | 1000 | 0.661× | 0.730× | 0.645× |
| windows | list / forward (native_view_update_cpu) | 100000 | 1.298× | 1.182× | 1.183× |
| windows | list / jump (native_view_update_cpu) | 100000 | 1.215× | 1.199× | 1.197× |
| windows | list / expand (native_view_update_cpu) | 100000 | 0.734× | 0.645× | 0.560× |
| windows | list / resize (native_view_update_cpu) | 100000 | 0.634× | 0.663× | 0.616× |
| windows | list / forward (native_view_update_cpu) | 1000000 | 1.182× | 1.095× | 0.888× |
| windows | list / jump (native_view_update_cpu) | 1000000 | 1.242× | 1.496× | 1.536× |
| windows | list / expand (native_view_update_cpu) | 1000000 | 0.841× | 1.047× | 0.995× |
| windows | list / resize (native_view_update_cpu) | 1000000 | 0.647× | 0.706× | 0.857× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.143× | 1.310× | 1.539× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.075× | 1.210× | 1.206× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.027× | 1.046× | 1.034× |
