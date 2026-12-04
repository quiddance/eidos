# Native update and bitmap comparison

Durations measure elapsed time around UI-thread update/layout or offscreen bitmap replay, including scheduling delays. Frame presentation and refresh-rate guarantees are unverified.

| Platform | Implementation | Workload / operation | Count | p50 ms | p95 ms | p99 ms |
| --- | --- | --- | ---: | ---: | ---: | ---: |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.241 | 0.357 | 0.568 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.038 | 1.283 | 1.769 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.064 | 0.123 | 0.262 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.140 | 0.173 | 0.246 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.240 | 0.345 | 0.405 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 1.032 | 1.093 | 1.262 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.048 | 0.068 | 0.069 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.142 | 0.149 | 0.153 |
| macos | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.237 | 0.303 | 0.344 |
| macos | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 1.020 | 1.055 | 1.077 |
| macos | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.047 | 0.066 | 0.067 |
| macos | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.127 | 0.146 | 0.148 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.369 | 1.425 | 1.492 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 13.625 | 14.186 | 14.609 |
| macos | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 132.924 | 142.323 | 145.109 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.263 | 0.341 | 0.393 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 1.284 | 1.550 | 1.738 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.105 | 0.114 | 0.125 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.284 | 0.352 | 0.448 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.221 | 0.274 | 0.294 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 1.253 | 1.409 | 1.587 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.102 | 0.116 | 0.160 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.280 | 0.320 | 0.380 |
| macos | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.222 | 0.288 | 0.356 |
| macos | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 1.194 | 1.320 | 1.422 |
| macos | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.066 | 0.106 | 0.108 |
| macos | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.278 | 0.327 | 0.376 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.244 | 1.296 | 1.331 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.024 | 0.025 | 0.026 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 12.289 | 12.654 | 12.782 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 0.190 | 0.197 | 0.208 |
| macos | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 127.775 | 131.599 | 134.404 |
| macos | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 2.384 | 2.647 | 2.704 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.147 | 0.206 | 0.221 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.431 | 0.465 | 0.497 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.100 | 0.121 | 0.138 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.107 | 0.128 | 0.144 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.147 | 0.205 | 0.214 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.428 | 0.708 | 3.151 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.067 | 0.119 | 0.121 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.083 | 0.129 | 0.142 |
| ios | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.148 | 0.207 | 0.216 |
| ios | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.420 | 0.448 | 0.531 |
| ios | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.088 | 0.118 | 0.134 |
| ios | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.085 | 0.128 | 0.161 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.197 | 1.248 | 1.287 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.908 | 12.252 | 12.382 |
| ios | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 118.276 | 122.455 | 124.019 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.274 | 0.393 | 0.453 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.781 | 0.960 | 1.092 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.126 | 0.150 | 0.228 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.224 | 0.285 | 0.370 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.255 | 0.333 | 0.376 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.761 | 0.897 | 1.189 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.123 | 0.141 | 0.223 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.225 | 0.301 | 0.364 |
| ios | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.287 | 0.444 | 0.579 |
| ios | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.795 | 1.397 | 2.649 |
| ios | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.134 | 0.273 | 0.370 |
| ios | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.232 | 0.345 | 0.598 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.185 | 1.306 | 1.455 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.060 | 0.108 | 0.130 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 11.315 | 11.887 | 12.185 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 0.233 | 0.252 | 0.266 |
| ios | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 111.228 | 113.576 | 114.755 |
| ios | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 2.454 | 2.688 | 2.812 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.144 | 0.206 | 0.243 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.397 | 0.431 | 0.450 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.097 | 0.119 | 0.130 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.069 | 0.124 | 0.133 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.144 | 0.203 | 0.208 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.405 | 0.436 | 0.496 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.085 | 0.121 | 0.129 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.094 | 0.131 | 0.154 |
| ipados | handwritten-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.146 | 0.210 | 0.224 |
| ipados | handwritten-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.396 | 0.444 | 0.515 |
| ipados | handwritten-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.062 | 0.114 | 0.116 |
| ipados | handwritten-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.067 | 0.121 | 0.125 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.532 | 1.596 | 1.614 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 15.047 | 15.336 | 15.431 |
| ipados | handwritten-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 149.039 | 152.092 | 154.132 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 1000 | 0.246 | 0.330 | 0.396 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 1000 | 0.703 | 0.772 | 0.862 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 1000 | 0.053 | 0.122 | 0.125 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 1000 | 0.211 | 0.242 | 0.284 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 100000 | 0.245 | 0.324 | 0.363 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 100000 | 0.692 | 0.753 | 0.782 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 100000 | 0.087 | 0.126 | 0.132 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 100000 | 0.178 | 0.217 | 0.236 |
| ipados | eidos-apple-native | list / forward (native_view_update_cpu) | 1000000 | 0.243 | 0.325 | 0.339 |
| ipados | eidos-apple-native | list / jump (native_view_update_cpu) | 1000000 | 0.696 | 0.741 | 0.768 |
| ipados | eidos-apple-native | list / expand (native_view_update_cpu) | 1000000 | 0.090 | 0.126 | 0.142 |
| ipados | eidos-apple-native | list / resize (native_view_update_cpu) | 1000000 | 0.207 | 0.254 | 0.293 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.474 | 1.538 | 1.579 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 100 | 0.029 | 0.033 | 0.051 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 14.429 | 14.823 | 14.921 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 1000 | 0.235 | 0.258 | 0.297 |
| ipados | eidos-apple-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 143.136 | 150.052 | 151.263 |
| ipados | eidos-apple-native | drawing / update (retained_list_update_cpu) | 10000 | 2.558 | 2.758 | 2.914 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 1000 | 0.133 | 0.479 | 1.159 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 1000 | 1.028 | 3.192 | 3.848 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 1000 | 0.122 | 0.360 | 1.073 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 1000 | 0.456 | 1.071 | 1.962 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 100000 | 0.110 | 0.251 | 0.368 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 100000 | 0.621 | 1.087 | 1.779 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 100000 | 0.090 | 0.153 | 0.229 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 100000 | 0.328 | 0.530 | 1.082 |
| android | handwritten-android-native | list / forward (native_view_update_cpu) | 1000000 | 0.106 | 0.160 | 0.188 |
| android | handwritten-android-native | list / jump (native_view_update_cpu) | 1000000 | 0.491 | 0.574 | 0.609 |
| android | handwritten-android-native | list / expand (native_view_update_cpu) | 1000000 | 0.058 | 0.090 | 0.104 |
| android | handwritten-android-native | list / resize (native_view_update_cpu) | 1000000 | 0.282 | 0.319 | 0.520 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.447 | 0.471 | 0.513 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 4.123 | 4.312 | 4.427 |
| android | handwritten-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 42.000 | 52.485 | 59.176 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 1000 | 0.171 | 0.278 | 0.403 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 1000 | 0.863 | 1.249 | 1.944 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 1000 | 0.107 | 0.145 | 0.205 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 1000 | 0.331 | 0.492 | 0.781 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 100000 | 0.133 | 0.199 | 0.266 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 100000 | 0.849 | 1.469 | 2.022 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 100000 | 0.085 | 0.110 | 0.204 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 100000 | 0.311 | 0.443 | 0.857 |
| android | eidos-android-native | list / forward (native_view_update_cpu) | 1000000 | 0.137 | 0.213 | 0.402 |
| android | eidos-android-native | list / jump (native_view_update_cpu) | 1000000 | 0.860 | 1.504 | 2.288 |
| android | eidos-android-native | list / expand (native_view_update_cpu) | 1000000 | 0.092 | 0.217 | 0.280 |
| android | eidos-android-native | list / resize (native_view_update_cpu) | 1000000 | 0.313 | 0.404 | 1.035 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.460 | 0.616 | 0.761 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 100 | 0.024 | 0.053 | 0.330 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 4.292 | 4.834 | 5.747 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 1000 | 0.215 | 0.906 | 2.174 |
| android | eidos-android-native | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 42.347 | 48.420 | 58.056 |
| android | eidos-android-native | drawing / update (retained_list_update_cpu) | 10000 | 3.537 | 4.399 | 4.829 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.149 | 0.227 | 0.265 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 0.303 | 0.325 | 0.351 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.081 | 0.176 | 0.215 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 0.045 | 0.081 | 0.088 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.142 | 0.206 | 0.220 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 0.304 | 0.329 | 0.357 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 0.082 | 0.169 | 0.177 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 0.025 | 0.074 | 0.087 |
| linux | handwritten-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.142 | 0.189 | 0.215 |
| linux | handwritten-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 0.303 | 0.327 | 0.337 |
| linux | handwritten-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 0.075 | 0.169 | 0.177 |
| linux | handwritten-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 0.028 | 0.073 | 0.081 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.931 | 1.006 | 1.091 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 9.169 | 9.896 | 11.441 |
| linux | handwritten-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 91.506 | 93.976 | 98.252 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000 | 0.184 | 0.235 | 0.267 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000 | 1.348 | 1.841 | 2.145 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000 | 0.174 | 0.193 | 0.205 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000 | 0.105 | 0.130 | 0.157 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 100000 | 0.186 | 0.234 | 0.270 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 100000 | 1.288 | 1.570 | 2.012 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 100000 | 0.184 | 0.195 | 0.221 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 100000 | 0.092 | 0.127 | 0.150 |
| linux | eidos-gtk-cairo | list / forward (native_view_update_cpu) | 1000000 | 0.187 | 0.235 | 0.272 |
| linux | eidos-gtk-cairo | list / jump (native_view_update_cpu) | 1000000 | 1.268 | 1.349 | 1.394 |
| linux | eidos-gtk-cairo | list / expand (native_view_update_cpu) | 1000000 | 0.130 | 0.195 | 0.197 |
| linux | eidos-gtk-cairo | list / resize (native_view_update_cpu) | 1000000 | 0.093 | 0.128 | 0.140 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.940 | 0.968 | 1.018 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 100 | 0.026 | 0.031 | 0.036 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 9.165 | 9.487 | 10.388 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 1000 | 0.244 | 0.290 | 0.309 |
| linux | eidos-gtk-cairo | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 91.799 | 94.187 | 96.498 |
| linux | eidos-gtk-cairo | drawing / update (retained_list_update_cpu) | 10000 | 2.273 | 2.408 | 2.505 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 1.473 | 1.997 | 2.624 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 5.895 | 6.408 | 6.729 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 1.021 | 1.213 | 1.381 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 2.987 | 3.373 | 3.502 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 1.403 | 1.788 | 1.958 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 5.720 | 6.791 | 7.796 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 0.939 | 1.227 | 1.347 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 2.946 | 3.269 | 3.463 |
| windows | handwritten-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 1.374 | 1.737 | 1.861 |
| windows | handwritten-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 5.829 | 7.862 | 8.084 |
| windows | handwritten-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 0.989 | 1.246 | 1.398 |
| windows | handwritten-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 2.978 | 3.375 | 4.171 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.280 | 1.355 | 1.487 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 10.928 | 13.290 | 14.812 |
| windows | handwritten-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 107.585 | 116.040 | 131.120 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000 | 1.778 | 2.138 | 2.287 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000 | 7.181 | 9.358 | 11.804 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000 | 0.791 | 1.266 | 1.450 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000 | 1.855 | 2.273 | 2.659 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 100000 | 1.686 | 2.056 | 2.250 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 100000 | 7.096 | 7.637 | 9.909 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 100000 | 0.763 | 1.027 | 1.156 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 100000 | 1.800 | 2.116 | 2.172 |
| windows | eidos-win32-gdiplus | list / forward (native_view_update_cpu) | 1000000 | 1.737 | 2.160 | 3.022 |
| windows | eidos-win32-gdiplus | list / jump (native_view_update_cpu) | 1000000 | 7.173 | 7.877 | 8.386 |
| windows | eidos-win32-gdiplus | list / expand (native_view_update_cpu) | 1000000 | 0.776 | 1.105 | 1.249 |
| windows | eidos-win32-gdiplus | list / resize (native_view_update_cpu) | 1000000 | 1.818 | 2.264 | 3.200 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.642 | 1.753 | 1.887 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 100 | 0.066 | 0.085 | 0.129 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 12.998 | 13.698 | 15.454 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 1000 | 0.831 | 0.952 | 1.117 |
| windows | eidos-win32-gdiplus | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 128.788 | 142.315 | 152.386 |
| windows | eidos-win32-gdiplus | drawing / update (retained_list_update_cpu) | 10000 | 8.216 | 8.912 | 10.236 |

Ratios below are Eidos divided by native; above 1 means Eidos took longer. Only matching environment metadata and workloads are compared.

| Platform | Workload / operation | Count | p50 ratio | p95 ratio | p99 ratio |
| --- | --- | ---: | ---: | ---: | ---: |
| macos | list / forward (native_view_update_cpu) | 1000 | 1.092× | 0.953× | 0.692× |
| macos | list / jump (native_view_update_cpu) | 1000 | 1.237× | 1.208× | 0.983× |
| macos | list / expand (native_view_update_cpu) | 1000 | 1.636× | 0.927× | 0.476× |
| macos | list / resize (native_view_update_cpu) | 1000 | 2.032× | 2.036× | 1.822× |
| macos | list / forward (native_view_update_cpu) | 100000 | 0.918× | 0.793× | 0.726× |
| macos | list / jump (native_view_update_cpu) | 100000 | 1.213× | 1.290× | 1.257× |
| macos | list / expand (native_view_update_cpu) | 100000 | 2.118× | 1.694× | 2.327× |
| macos | list / resize (native_view_update_cpu) | 100000 | 1.972× | 2.146× | 2.479× |
| macos | list / forward (native_view_update_cpu) | 1000000 | 0.939× | 0.949× | 1.035× |
| macos | list / jump (native_view_update_cpu) | 1000000 | 1.171× | 1.251× | 1.321× |
| macos | list / expand (native_view_update_cpu) | 1000000 | 1.404× | 1.594× | 1.605× |
| macos | list / resize (native_view_update_cpu) | 1000000 | 2.192× | 2.230× | 2.544× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.908× | 0.910× | 0.892× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.902× | 0.892× | 0.875× |
| macos | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 0.961× | 0.925× | 0.926× |
| ios | list / forward (native_view_update_cpu) | 1000 | 1.858× | 1.908× | 2.054× |
| ios | list / jump (native_view_update_cpu) | 1000 | 1.814× | 2.064× | 2.194× |
| ios | list / expand (native_view_update_cpu) | 1000 | 1.267× | 1.241× | 1.647× |
| ios | list / resize (native_view_update_cpu) | 1000 | 2.089× | 2.221× | 2.573× |
| ios | list / forward (native_view_update_cpu) | 100000 | 1.735× | 1.627× | 1.761× |
| ios | list / jump (native_view_update_cpu) | 100000 | 1.776× | 1.267× | 0.377× |
| ios | list / expand (native_view_update_cpu) | 100000 | 1.841× | 1.176× | 1.840× |
| ios | list / resize (native_view_update_cpu) | 100000 | 2.704× | 2.340× | 2.558× |
| ios | list / forward (native_view_update_cpu) | 1000000 | 1.938× | 2.147× | 2.675× |
| ios | list / jump (native_view_update_cpu) | 1000000 | 1.895× | 3.121× | 4.985× |
| ios | list / expand (native_view_update_cpu) | 1000000 | 1.521× | 2.311× | 2.754× |
| ios | list / resize (native_view_update_cpu) | 1000000 | 2.718× | 2.694× | 3.719× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.990× | 1.047× | 1.131× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.950× | 0.970× | 0.984× |
| ios | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 0.940× | 0.927× | 0.925× |
| ipados | list / forward (native_view_update_cpu) | 1000 | 1.705× | 1.597× | 1.630× |
| ipados | list / jump (native_view_update_cpu) | 1000 | 1.772× | 1.790× | 1.917× |
| ipados | list / expand (native_view_update_cpu) | 1000 | 0.548× | 1.022× | 0.968× |
| ipados | list / resize (native_view_update_cpu) | 1000 | 3.082× | 1.944× | 2.141× |
| ipados | list / forward (native_view_update_cpu) | 100000 | 1.704× | 1.599× | 1.747× |
| ipados | list / jump (native_view_update_cpu) | 100000 | 1.706× | 1.727× | 1.576× |
| ipados | list / expand (native_view_update_cpu) | 100000 | 1.015× | 1.041× | 1.027× |
| ipados | list / resize (native_view_update_cpu) | 100000 | 1.887× | 1.657× | 1.530× |
| ipados | list / forward (native_view_update_cpu) | 1000000 | 1.667× | 1.544× | 1.514× |
| ipados | list / jump (native_view_update_cpu) | 1000000 | 1.755× | 1.668× | 1.493× |
| ipados | list / expand (native_view_update_cpu) | 1000000 | 1.468× | 1.104× | 1.225× |
| ipados | list / resize (native_view_update_cpu) | 1000000 | 3.082× | 2.097× | 2.350× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 0.962× | 0.964× | 0.978× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 0.959× | 0.967× | 0.967× |
| ipados | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 0.960× | 0.987× | 0.981× |
| android | list / forward (native_view_update_cpu) | 1000 | 1.281× | 0.580× | 0.348× |
| android | list / jump (native_view_update_cpu) | 1000 | 0.839× | 0.391× | 0.505× |
| android | list / expand (native_view_update_cpu) | 1000 | 0.878× | 0.404× | 0.191× |
| android | list / resize (native_view_update_cpu) | 1000 | 0.726× | 0.459× | 0.398× |
| android | list / forward (native_view_update_cpu) | 100000 | 1.216× | 0.793× | 0.722× |
| android | list / jump (native_view_update_cpu) | 100000 | 1.366× | 1.351× | 1.137× |
| android | list / expand (native_view_update_cpu) | 100000 | 0.952× | 0.718× | 0.891× |
| android | list / resize (native_view_update_cpu) | 100000 | 0.949× | 0.836× | 0.792× |
| android | list / forward (native_view_update_cpu) | 1000000 | 1.291× | 1.338× | 2.142× |
| android | list / jump (native_view_update_cpu) | 1000000 | 1.753× | 2.618× | 3.755× |
| android | list / expand (native_view_update_cpu) | 1000000 | 1.579× | 2.401× | 2.693× |
| android | list / resize (native_view_update_cpu) | 1000000 | 1.110× | 1.265× | 1.990× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.031× | 1.308× | 1.485× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.041× | 1.121× | 1.298× |
| android | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.008× | 0.923× | 0.981× |
| linux | list / forward (native_view_update_cpu) | 1000 | 1.241× | 1.035× | 1.009× |
| linux | list / jump (native_view_update_cpu) | 1000 | 4.456× | 5.672× | 6.116× |
| linux | list / expand (native_view_update_cpu) | 1000 | 2.146× | 1.097× | 0.951× |
| linux | list / resize (native_view_update_cpu) | 1000 | 2.298× | 1.602× | 1.780× |
| linux | list / forward (native_view_update_cpu) | 100000 | 1.307× | 1.135× | 1.226× |
| linux | list / jump (native_view_update_cpu) | 100000 | 4.239× | 4.769× | 5.634× |
| linux | list / expand (native_view_update_cpu) | 100000 | 2.260× | 1.153× | 1.243× |
| linux | list / resize (native_view_update_cpu) | 100000 | 3.679× | 1.710× | 1.726× |
| linux | list / forward (native_view_update_cpu) | 1000000 | 1.313× | 1.240× | 1.268× |
| linux | list / jump (native_view_update_cpu) | 1000000 | 4.185× | 4.125× | 4.134× |
| linux | list / expand (native_view_update_cpu) | 1000000 | 1.721× | 1.154× | 1.112× |
| linux | list / resize (native_view_update_cpu) | 1000000 | 3.381× | 1.738× | 1.738× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.009× | 0.962× | 0.933× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.000× | 0.959× | 0.908× |
| linux | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.003× | 1.002× | 0.982× |
| windows | list / forward (native_view_update_cpu) | 1000 | 1.207× | 1.070× | 0.872× |
| windows | list / jump (native_view_update_cpu) | 1000 | 1.218× | 1.460× | 1.754× |
| windows | list / expand (native_view_update_cpu) | 1000 | 0.775× | 1.044× | 1.050× |
| windows | list / resize (native_view_update_cpu) | 1000 | 0.621× | 0.674× | 0.759× |
| windows | list / forward (native_view_update_cpu) | 100000 | 1.202× | 1.150× | 1.149× |
| windows | list / jump (native_view_update_cpu) | 100000 | 1.241× | 1.125× | 1.271× |
| windows | list / expand (native_view_update_cpu) | 100000 | 0.813× | 0.837× | 0.858× |
| windows | list / resize (native_view_update_cpu) | 100000 | 0.611× | 0.647× | 0.627× |
| windows | list / forward (native_view_update_cpu) | 1000000 | 1.264× | 1.244× | 1.624× |
| windows | list / jump (native_view_update_cpu) | 1000000 | 1.231× | 1.002× | 1.037× |
| windows | list / expand (native_view_update_cpu) | 1000000 | 0.785× | 0.886× | 0.893× |
| windows | list / resize (native_view_update_cpu) | 1000000 | 0.611× | 0.671× | 0.767× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 100 | 1.283× | 1.294× | 1.269× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 1000 | 1.189× | 1.031× | 1.043× |
| windows | drawing / replay (offscreen_bitmap_replay_cpu) | 10000 | 1.197× | 1.226× | 1.162× |
