#include "eidos.h"
#include "generated_app.h"
#include <jni.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static EidosApp *app(jlong value) { return (EidosApp *)(intptr_t)value; }
static void check(JNIEnv *env, EidosApp *a, int success) {
  if (!success && !(*env)->ExceptionCheck(env)) {
    jclass cls = (*env)->FindClass(env, "java/lang/IllegalStateException");
    const char *message = a ? eidos_last_error(a) : "Invalid native argument";
    if (cls)
      (*env)->ThrowNew(env, cls, message ? message : "Native runtime error");
  }
}
JNIEXPORT jlong JNICALL Java_dev_eidos_EidosHost_create(JNIEnv *env,
                                                        jobject self) {
  (void)self;
  EidosApp *a = eidos_create();
  check(env, a, eidos_configure(a));
  if ((*env)->ExceptionCheck(env)) {
    eidos_destroy(a);
    return 0;
  }
  return (jlong)(intptr_t)a;
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_destroy(JNIEnv *env,
                                                        jobject self, jlong a) {
  (void)env;
  (void)self;
  eidos_destroy(app(a));
}
static char *utf8(JNIEnv *env, jbyteArray bytes) {
  if ((*env)->ExceptionCheck(env))
    return NULL;
  if (!bytes) {
    check(env, NULL, 0);
    return NULL;
  }
  jsize n = (*env)->GetArrayLength(env, bytes);
  char *result = calloc((size_t)n + 1, 1);
  if (!result) {
    (*env)->ThrowNew(env, (*env)->FindClass(env, "java/lang/OutOfMemoryError"),
                     "UTF-8 buffer");
    return NULL;
  }
  (*env)->GetByteArrayRegion(env, bytes, 0, n, (jbyte *)result);
  if ((*env)->ExceptionCheck(env)) {
    free(result);
    return NULL;
  }
  return result;
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_setBytes(JNIEnv *env,
                                                         jobject self, jlong a,
                                                         jbyteArray state,
                                                         jbyteArray value) {
  (void)self;
  char *s = utf8(env, state), *v = utf8(env, value);
  if (s && v)
    check(env, app(a), eidos_set(app(a), s, v));
  free(s);
  free(v);
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_actionBytes(
    JNIEnv *env, jobject self, jlong a, jint kind, jbyteArray state,
    jbyteArray argument) {
  (void)self;
  char *s = utf8(env, state), *v = utf8(env, argument);
  if (s && v)
    check(env, app(a), eidos_action(app(a), kind, s, v));
  free(s);
  free(v);
}
JNIEXPORT jint JNICALL Java_dev_eidos_EidosHost_dirty(JNIEnv *env, jobject self,
                                                      jlong a) {
  (void)env;
  (void)self;
  uint32_t id;
  return eidos_poll_dirty(app(a), &id) ? (jint)id : -1;
}
JNIEXPORT jbyteArray JNICALL Java_dev_eidos_EidosHost_textBytes(JNIEnv *env,
                                                                jobject self,
                                                                jlong a,
                                                                jint id) {
  (void)self;
  const char *text = eidos_text(app(a), id);
  if (!text) {
    check(env, app(a), 0);
    return NULL;
  }
  jsize n = (jsize)strlen(text);
  jbyteArray result = (*env)->NewByteArray(env, n);
  if (result)
    (*env)->SetByteArrayRegion(env, result, 0, n, (const jbyte *)text);
  return result;
}
typedef struct {
  JNIEnv *env;
  jobject self;
  jmethodID measure;
} Context;
static EidosSize measure(void *context, uint32_t id, float width,
                         float height) {
  Context *c = context;
  if ((*c->env)->ExceptionCheck(c->env))
    return (EidosSize){0, 0};
  jfloatArray result = (*c->env)->CallObjectMethod(c->env, c->self, c->measure,
                                                   (jint)id, width, height);
  if (!result || (*c->env)->ExceptionCheck(c->env))
    return (EidosSize){0, 0};
  jfloat values[2] = {0, 0};
  (*c->env)->GetFloatArrayRegion(c->env, result, 0, 2, values);
  (*c->env)->DeleteLocalRef(c->env, result);
  if ((*c->env)->ExceptionCheck(c->env))
    return (EidosSize){0, 0};
  return (EidosSize){values[0], values[1]};
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_layout(JNIEnv *env,
                                                       jobject self, jlong a,
                                                       jfloat width,
                                                       jfloat height) {
  jclass cls = (*env)->GetObjectClass(env, self);
  if (!cls)
    return;
  Context context = {env, self,
                     (*env)->GetMethodID(env, cls, "measure", "(IFF)[F")};
  if (!context.measure)
    return;
  check(env, app(a), eidos_layout(app(a), width, height, measure, &context));
}
JNIEXPORT jfloatArray JNICALL Java_dev_eidos_EidosHost_rect(JNIEnv *env,
                                                            jobject self,
                                                            jlong a, jint id) {
  (void)self;
  EidosRect r = {0};
  if (!eidos_rect(app(a), id, &r)) {
    check(env, app(a), 0);
    return NULL;
  }
  jfloat values[4] = {r.x, r.y, r.width, r.height};
  jfloatArray result = (*env)->NewFloatArray(env, 4);
  if (result)
    (*env)->SetFloatArrayRegion(env, result, 0, 4, values);
  return result;
}
