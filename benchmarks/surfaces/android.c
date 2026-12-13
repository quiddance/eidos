#include "eidos_ui.h"
#include <jni.h>

EidosUi *perf_create(uint32_t kind);
uint64_t perf_tick(uint32_t frame);
int32_t perf_drag(EidosUi *app, uint32_t phase, uint32_t frame);

JNIEXPORT jlong JNICALL Java_dev_eidos_AndroidBench_create(JNIEnv *env, jclass cls,
                                                           jint kind) {
  return (jlong)(intptr_t)perf_create(kind);
}
JNIEXPORT jlong JNICALL Java_dev_eidos_AndroidBench_tick(JNIEnv *env, jclass cls,
                                                         jint frame) {
  return (jlong)perf_tick(frame);
}
JNIEXPORT jint JNICALL Java_dev_eidos_AndroidBench_drag(JNIEnv *env, jclass cls,
                                                        jlong app, jint phase,
                                                        jint frame) {
  return perf_drag((EidosUi *)(intptr_t)app, phase, frame);
}
