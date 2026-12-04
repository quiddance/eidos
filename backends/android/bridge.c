#include "eidos_ui.h"
#include <jni.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static EidosUi *app(jlong value) { return (EidosUi *)(intptr_t)value; }
static void fail(JNIEnv *env, const char *message) {
  if ((*env)->ExceptionCheck(env))
    return;
  jclass cls = (*env)->FindClass(env, "java/lang/IllegalStateException");
  if (cls)
    (*env)->ThrowNew(env, cls, message);
}
static void check(JNIEnv *env, EidosUi *app, int ok) {
  if (ok || (*env)->ExceptionCheck(env))
    return;
  EidosBytes error = eidos_ui_last_error(app);
  char *text = calloc(error.len + 1, 1);
  if (text) {
    if (error.len)
      memcpy(text, error.data, error.len);
    fail(env, text);
    free(text);
  } else
    fail(env, "Native runtime error");
}
static jbyteArray bytes(JNIEnv *env, EidosBytes value) {
  if (!value.len)
    return NULL;
  if (value.len > INT32_MAX) {
    fail(env, "Native string too long");
    return NULL;
  }
  jbyteArray result = (*env)->NewByteArray(env, (jsize)value.len);
  if (result && value.len)
    (*env)->SetByteArrayRegion(env, result, 0, (jsize)value.len,
                               (const jbyte *)value.data);
  return result;
}
JNIEXPORT jlong JNICALL Java_dev_eidos_EidosHost_create(JNIEnv *env,
                                                        jobject self) {
  (void)self;
  EidosUi *value = eidos_app_create();
  if (!value)
    fail(env, "Could not create Eidos application");
  return (jlong)(intptr_t)value;
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_destroy(JNIEnv *env,
                                                        jobject self,
                                                        jlong value) {
  (void)env;
  (void)self;
  eidos_ui_destroy(app(value));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_event(JNIEnv *env, jobject self,
                                                      jlong value, jint id,
                                                      jint kind,
                                                      jbyteArray text,
                                                      jboolean checked) {
  (void)self;
  if (!text) {
    fail(env, "Missing event text");
    return;
  }
  jsize len = (*env)->GetArrayLength(env, text);
  jbyte *data = (*env)->GetByteArrayElements(env, text, NULL);
  if (!data)
    return;
  check(env, app(value),
        eidos_ui_event(app(value), id, kind,
                       (EidosBytes){(const uint8_t *)data, (size_t)len},
                       checked));
  (*env)->ReleaseByteArrayElements(env, text, data, JNI_ABORT);
}
JNIEXPORT jint JNICALL Java_dev_eidos_EidosHost_updates(JNIEnv *env,
                                                        jobject self,
                                                        jlong value) {
  jclass cls = (*env)->GetObjectClass(env, self);
  if (!cls)
    return 0;
  jmethodID apply = (*env)->GetMethodID(env, cls, "apply", "(IIII[B[BZI)V");
  if (!apply)
    return 0;
  jmethodID appearance =
      (*env)->GetMethodID(env, cls, "appearance", "(IIIIIFFFFZF)V");
  if (!appearance)
    return 0;
  jmethodID virtual_metrics =
      (*env)->GetMethodID(env, cls, "virtualMetrics", "(IDD)V");
  jmethodID drawing =
      (*env)->GetMethodID(env, cls, "drawing", "(IFF[I[I[F[[B)V");
  if (!virtual_metrics || !drawing)
    return 0;
  EidosCommands batch = {0};
  check(env, app(value), eidos_ui_updates(app(value), &batch));
  if ((*env)->ExceptionCheck(env))
    return 0;
  for (size_t i = 0; i < batch.len; i++) {
    const EidosCommand *c = &batch.data[i];
    if (c->op == EIDOS_SET_VIRTUAL) {
      (*env)->CallVoidMethod(env, self, virtual_metrics, (jint)c->id,
                             c->virtual_info.extent, c->virtual_info.offset);
      if ((*env)->ExceptionCheck(env))
        return 0;
      continue;
    }
    if (c->op == EIDOS_SET_DRAWING) {
      const EidosDrawing *d = &c->drawing;
      if (d->len > INT32_MAX / 8) {
        fail(env, "Drawing too large");
        return 0;
      }
      if ((*env)->PushLocalFrame(env, 16) < 0)
        return 0;
      jsize count = (jsize)d->len;
      jintArray ops = (*env)->NewIntArray(env, count),
                colors = (*env)->NewIntArray(env, count);
      jfloatArray args = (*env)->NewFloatArray(env, count * 8);
      jclass byte_array = (*env)->FindClass(env, "[B");
      jobjectArray texts =
          byte_array ? (*env)->NewObjectArray(env, count, byte_array, NULL)
                     : NULL;
      if (!ops || !colors || !args || !texts) {
        (*env)->PopLocalFrame(env, NULL);
        return 0;
      }
      if (count == 0) {
        (*env)->CallVoidMethod(env, self, drawing, (jint)c->id, d->width,
                               d->height, ops, colors, args, texts);
        (*env)->PopLocalFrame(env, NULL);
        if ((*env)->ExceptionCheck(env))
          return 0;
        continue;
      }
      jint *op_data = (*env)->GetIntArrayElements(env, ops, NULL);
      jint *color_data = (*env)->GetIntArrayElements(env, colors, NULL);
      jfloat *arg_data = (*env)->GetFloatArrayElements(env, args, NULL);
      if (!op_data || !color_data || !arg_data) {
        if (op_data)
          (*env)->ReleaseIntArrayElements(env, ops, op_data, JNI_ABORT);
        if (color_data)
          (*env)->ReleaseIntArrayElements(env, colors, color_data, JNI_ABORT);
        if (arg_data)
          (*env)->ReleaseFloatArrayElements(env, args, arg_data, JNI_ABORT);
        (*env)->PopLocalFrame(env, NULL);
        return 0;
      }
      for (jsize j = 0; j < count; j++) {
        const EidosDrawCommand *draw = &d->commands[j];
        op_data[j] = (jint)draw->op;
        color_data[j] = (jint)draw->color;
        memcpy(arg_data + j * 8, draw->args, sizeof(draw->args));
        if (draw->text.len) {
          jbyteArray text = bytes(env, draw->text);
          if (text) {
            (*env)->SetObjectArrayElement(env, texts, j, text);
            (*env)->DeleteLocalRef(env, text);
          }
        }
        if ((*env)->ExceptionCheck(env))
          break;
      }
      (*env)->ReleaseIntArrayElements(env, ops, op_data, 0);
      (*env)->ReleaseIntArrayElements(env, colors, color_data, 0);
      (*env)->ReleaseFloatArrayElements(env, args, arg_data, 0);
      if ((*env)->ExceptionCheck(env)) {
        (*env)->PopLocalFrame(env, NULL);
        return 0;
      }
      (*env)->CallVoidMethod(env, self, drawing, (jint)c->id, d->width,
                             d->height, ops, colors, args, texts);
      (*env)->PopLocalFrame(env, NULL);
      if ((*env)->ExceptionCheck(env))
        return 0;
      continue;
    }
    if (c->op == EIDOS_SET_APPEARANCE) {
      const EidosAppearance *a = &c->appearance;
      (*env)->CallVoidMethod(env, self, appearance, (jint)c->id, (jint)a->mask,
                             (jint)a->background_rgba, (jint)a->foreground_rgba,
                             (jint)a->border_rgba, a->font_size,
                             a->border_width, a->corner_radius, a->opacity,
                             (jboolean)a->enabled, a->android_elevation);
      if ((*env)->ExceptionCheck(env))
        return 0;
      continue;
    }
    jbyteArray text = bytes(env, c->text);
    if ((*env)->ExceptionCheck(env))
      return 0;
    jbyteArray label = bytes(env, c->label);
    if ((*env)->ExceptionCheck(env)) {
      if (text)
        (*env)->DeleteLocalRef(env, text);
      return 0;
    }
    (*env)->CallVoidMethod(env, self, apply, (jint)c->op, (jint)c->id,
                           (jint)c->parent, (jint)c->kind, text, label,
                           (jboolean)c->checked, (jint)c->index);
    if (text)
      (*env)->DeleteLocalRef(env, text);
    if (label)
      (*env)->DeleteLocalRef(env, label);
    if ((*env)->ExceptionCheck(env))
      return 0;
  }
  return (jint)batch.len;
}
typedef struct {
  JNIEnv *env;
  jobject self;
  jmethodID measure;
} Context;
static EidosUiSize measure(void *context, uint32_t id, float width,
                           float height) {
  Context *c = context;
  if ((*c->env)->ExceptionCheck(c->env))
    return (EidosUiSize){0, 0};
  jfloatArray result = (*c->env)->CallObjectMethod(c->env, c->self, c->measure,
                                                   (jint)id, width, height);
  if (!result) {
    fail(c->env, "Missing native measurement");
    return (EidosUiSize){0, 0};
  }
  jfloat values[2] = {0};
  (*c->env)->GetFloatArrayRegion(c->env, result, 0, 2, values);
  (*c->env)->DeleteLocalRef(c->env, result);
  if ((*c->env)->ExceptionCheck(c->env))
    return (EidosUiSize){0, 0};
  return (EidosUiSize){values[0], values[1]};
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_layout(
    JNIEnv *env, jobject self, jlong value, jfloat width, jfloat height) {
  jclass cls = (*env)->GetObjectClass(env, self);
  if (!cls)
    return;
  Context context = {env, self,
                     (*env)->GetMethodID(env, cls, "measure", "(IFF)[F")};
  if (!context.measure)
    return;
  jmethodID apply = (*env)->GetMethodID(env, cls, "frames", "([I[F)V");
  if (!apply)
    return;
  EidosFrames batch = {0};
  check(env, app(value),
        eidos_ui_layout(app(value), width, height, measure, &context, &batch));
  if ((*env)->ExceptionCheck(env) || !batch.len)
    return;
  if (batch.len > INT32_MAX / 4) {
    fail(env, "Too many frames");
    return;
  }
  jintArray ids = (*env)->NewIntArray(env, (jsize)batch.len);
  if (!ids)
    return;
  jfloatArray frames = (*env)->NewFloatArray(env, (jsize)batch.len * 4);
  if (!frames)
    return;
  jint *iddata = (*env)->GetIntArrayElements(env, ids, NULL);
  if (!iddata)
    return;
  jfloat *data = (*env)->GetFloatArrayElements(env, frames, NULL);
  if (!data) {
    (*env)->ReleaseIntArrayElements(env, ids, iddata, JNI_ABORT);
    return;
  }
  for (size_t i = 0; i < batch.len; i++) {
    const EidosFrame *f = &batch.data[i];
    iddata[i] = f->id;
    data[i * 4] = f->x;
    data[i * 4 + 1] = f->y;
    data[i * 4 + 2] = f->width;
    data[i * 4 + 3] = f->height;
  }
  (*env)->ReleaseIntArrayElements(env, ids, iddata, 0);
  (*env)->ReleaseFloatArrayElements(env, frames, data, 0);
  (*env)->CallVoidMethod(env, self, apply, ids, frames);
}

JNIEXPORT void JNICALL
Java_dev_eidos_EidosHost_scroll(JNIEnv *env, jobject self, jlong value, jint id,
                                jdouble offset, jfloat width, jfloat height) {
  (void)self;
  check(env, app(value),
        eidos_ui_scroll(app(value), (uint32_t)id, offset, width, height));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosHost_pointer(
    JNIEnv *env, jobject self, jlong value, jint id, jint phase, jlong pointer,
    jfloat x, jfloat y, jint buttons, jint modifiers) {
  (void)self;
  check(env, app(value),
        eidos_ui_pointer(app(value), (uint32_t)id, (uint32_t)phase,
                         (uint64_t)pointer, x, y, (uint32_t)buttons,
                         (uint32_t)modifiers));
}
