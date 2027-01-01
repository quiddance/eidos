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
JNIEXPORT jlong JNICALL Java_dev_eidos_EidosViewHost_create(JNIEnv *env,
                                                            jobject self) {
  (void)self;
  EidosUi *value = eidos_app_create();
  if (!value)
    fail(env, "Could not create Eidos application");
  return (jlong)(intptr_t)value;
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_destroy(JNIEnv *env,
                                                            jobject self,
                                                            jlong value) {
  (void)env;
  (void)self;
  eidos_ui_destroy(app(value));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_event(
    JNIEnv *env, jobject self, jlong value, jint id, jint kind, jbyteArray text,
    jint checked) {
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
JNIEXPORT jint JNICALL Java_dev_eidos_EidosViewHost_updates(JNIEnv *env,
                                                            jobject self,
                                                            jlong value) {
  jclass cls = (*env)->GetObjectClass(env, self);
  if (!cls)
    return 0;
  jmethodID apply = (*env)->GetMethodID(env, cls, "apply", "(IIII[B[BZI)V");
  if (!apply)
    return 0;
  jmethodID appearance =
      (*env)->GetMethodID(env, cls, "appearance", "(IIIIIFFFFZF[BIZI)V");
  if (!appearance)
    return 0;
  jmethodID virtual_metrics =
      (*env)->GetMethodID(env, cls, "virtualMetrics", "(IDD)V");
  jmethodID drawing =
      (*env)->GetMethodID(env, cls, "drawing", "(IFF[I[I[F[[B)V");
  if (!virtual_metrics || !drawing)
    return 0;
  jmethodID extension =
      (*env)->GetMethodID(env, cls, "extension", "(III[B[BI[B)V");
  if (!extension)
    return 0;
  jmethodID service = (*env)->GetMethodID(env, cls, "service", "(III[B[B)V");
  if (!service)
    return 0;
  jmethodID image_prepare = (*env)->GetMethodID(env, cls, "imagePrepare", "(IIIJ)Z");
  jmethodID image_register = (*env)->GetMethodID(env, cls, "imageRegister", "(I[B)V");
  jmethodID image_release = (*env)->GetMethodID(env, cls, "imageRelease", "(I)V");
  if (!image_prepare || !image_register || !image_release) return 0;
  jmethodID focus_command = (*env)->GetMethodID(env, cls, "focusCommand", "(III)V");
  if (!focus_command) return 0;
  jmethodID shortcut_command = (*env)->GetMethodID(env, cls, "shortcutCommand", "(IIII[B[B)V");
  if (!shortcut_command) return 0;
  jmethodID menu_command = (*env)->GetMethodID(env, cls, "menuCommand", "(IIIII[B)V");
  jmethodID window_command = (*env)->GetMethodID(env, cls, "windowCommand", "(IJ)V");
  if (!menu_command || !window_command) return 0;
  jmethodID interaction_command = (*env)->GetMethodID(env,cls,"interactionCommand","(III[B)V");
  if(!interaction_command)return 0;
  EidosCommands batch = {0};
  check(env, app(value), eidos_ui_updates(app(value), &batch));
  if ((*env)->ExceptionCheck(env))
    return 0;
  for (size_t i = 0; i < batch.len; i++) {
    const EidosCommand *c = &batch.data[i];
    if(c->op>=24 && c->op<=29){
      if(c->text.len>16782000 || (c->text.len&&!c->text.data)){fail(env,"Invalid interaction operand");return 0;}
      if((*env)->PushLocalFrame(env,1)<0)return 0;
      jbyteArray payload=bytes(env,c->text);
      if(!(*env)->ExceptionCheck(env))(*env)->CallVoidMethod(env,self,interaction_command,(jint)c->op,(jint)c->id,(jint)c->index,payload);
      (*env)->PopLocalFrame(env,NULL);if((*env)->ExceptionCheck(env))return 0;continue;
    }
    if (c->op >= 17 && c->op <= 20) {
      if (c->text.len > 65536 || (c->text.len && !c->text.data)) { fail(env,"Invalid menu operand"); return 0; }
      if ((*env)->PushLocalFrame(env, 1) < 0) return 0;
      jbyteArray payload = bytes(env,c->text);
      if (!(*env)->ExceptionCheck(env)) (*env)->CallVoidMethod(env,self,menu_command,(jint)c->op,(jint)c->id,(jint)c->parent,(jint)c->kind,(jint)c->index,payload);
      (*env)->PopLocalFrame(env,NULL); if ((*env)->ExceptionCheck(env)) return 0; continue;
    }
    if (c->op >= 21 && c->op <= 23) {
      if (c->text.len != 8 || !c->text.data || c->id || c->index != 1) { fail(env,"Invalid window operand"); return 0; }
      uint64_t token=0;for(unsigned j=0;j<8;j++)token|=(uint64_t)c->text.data[j]<<(8*j);
      (*env)->CallVoidMethod(env,self,window_command,(jint)c->op,(jlong)token);
      if ((*env)->ExceptionCheck(env)) return 0;continue;
    }
    if (c->op == 15 || c->op == 16) {
      if (c->op == 15 && (c->text.len != 28 || !c->text.data || c->label.len == 0 || c->label.len > 256 || !c->label.data)) { fail(env,"Invalid shortcut command envelope"); return 0; }
      if (c->op == 16 && (c->id == 0 || c->text.len || c->label.len)) { fail(env,"Invalid shortcut removal"); return 0; }
      if ((*env)->PushLocalFrame(env, 2) < 0) return 0;
      jbyteArray primary = c->op == 16 ? NULL : bytes(env, c->text);
      jbyteArray label = c->op == 16 ? NULL : bytes(env, c->label);
      if (!(*env)->ExceptionCheck(env)) (*env)->CallVoidMethod(env, self, shortcut_command, (jint)c->op, (jint)c->id, (jint)c->parent, (jint)c->index, primary, label);
      (*env)->PopLocalFrame(env, NULL);
      if ((*env)->ExceptionCheck(env)) return 0;
      continue;
    }
    if (c->op == 13 || c->op == 14 || c->op == EIDOS_CANCEL_PENDING_FOCUS) {
      (*env)->CallVoidMethod(env, self, focus_command, (jint)c->op, (jint)c->id, (jint)c->index);
      if ((*env)->ExceptionCheck(env)) return 0;
      continue;
    }
    if (c->op == EIDOS_IMAGE_REGISTER || c->op == EIDOS_IMAGE_RELEASE) {
      if (c->op == EIDOS_IMAGE_RELEASE) {
        if (c->text.len != 0) { fail(env, "Image release has unexpected payload"); return 0; }
        (*env)->CallVoidMethod(env, self, image_release, (jint)c->id);
      } else {
        // Ask the host pool before allocating the one owned Java copy.
        jlong length = c->text.len && !c->text.data ? -1 :
            c->text.len > INT64_MAX ? INT64_MAX : (jlong)c->text.len;
        jboolean accepted = (*env)->CallBooleanMethod(env, self, image_prepare,
            (jint)c->id, (jint)c->index, (jint)c->kind, length);
        if ((*env)->ExceptionCheck(env)) return 0;
        if (accepted) {
          if ((*env)->PushLocalFrame(env, 1) < 0) return 0;
          jbyteArray encoded = bytes(env, c->text);
          if (!(*env)->ExceptionCheck(env))
            (*env)->CallVoidMethod(env, self, image_register, (jint)c->id, encoded);
          (*env)->PopLocalFrame(env, NULL);
        }
      }
      if ((*env)->ExceptionCheck(env)) return 0;
      continue;
    }
    if (c->op == EIDOS_SERVICE_REQUEST || c->op == EIDOS_SERVICE_CANCEL) {
      if ((*env)->PushLocalFrame(env, 2) < 0)
        return 0;
      int invalid_file_operand = c->op == EIDOS_SERVICE_REQUEST &&
          ((c->kind == 7 && c->text.len != 4) ||
           (c->kind == 8 && c->text.len > 16 * 1024 * 1024 + 259) ||
           ((c->kind == 9 || c->kind == 10) &&
            (c->text.len > 16916 || c->label.len != 0)));
      jbyteArray primary = invalid_file_operand ? NULL : bytes(env, c->text);
      jbyteArray secondary = invalid_file_operand && (c->kind == 9 || c->kind == 10) ? NULL : bytes(env, c->label);
      if (!(*env)->ExceptionCheck(env))
        (*env)->CallVoidMethod(env, self, service, (jint)c->op, (jint)c->id,
                              (jint)c->kind, primary, secondary);
      (*env)->PopLocalFrame(env, NULL);
      if ((*env)->ExceptionCheck(env))
        return 0;
      continue;
    }
    if (c->op == EIDOS_SET_EXTENSION ||
        (c->op == EIDOS_CREATE && c->kind == EIDOS_UI_EXTENSION)) {
      if ((*env)->PushLocalFrame(env, 4) < 0)
        return 0;
      jbyteArray name = bytes(env, c->native_extension.name);
      jbyteArray properties = bytes(env, c->native_extension.properties);
      jbyteArray label = bytes(env, c->label);
      if (!(*env)->ExceptionCheck(env))
        (*env)->CallVoidMethod(env, self, extension, (jint)c->op, (jint)c->id,
                               (jint)c->parent, label, name,
                               (jint)c->native_extension.version, properties);
      (*env)->PopLocalFrame(env, NULL);
      if ((*env)->ExceptionCheck(env))
        return 0;
      continue;
    }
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
      jbyteArray family = bytes(env, a->font_family);
      if ((*env)->ExceptionCheck(env))
        return 0;
      (*env)->CallVoidMethod(env, self, appearance, (jint)c->id, (jint)a->mask,
                             (jint)a->background_rgba, (jint)a->foreground_rgba,
                             (jint)a->border_rgba, a->font_size,
                             a->border_width, a->corner_radius, a->opacity,
                             (jboolean)a->enabled, a->android_elevation,
                             family, (jint)a->font_weight, (jboolean)a->font_italic,
                             (jint)a->hover_background_rgba);
      if (family)
        (*env)->DeleteLocalRef(env, family);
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
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_hostSnapshot(
    JNIEnv *env, jobject self, jlong value, jbyteArray payload) {
  (void)self;
  jsize length = (*env)->GetArrayLength(env, payload);
  jbyte *data = length ? (*env)->GetByteArrayElements(env, payload, NULL) : NULL;
  if (length && !data)
    return;
  int ok = eidos_ui_snapshot(app(value), (EidosBytes){(const uint8_t *)data, (size_t)length});
  if (data)
    (*env)->ReleaseByteArrayElements(env, payload, data, JNI_ABORT);
  check(env, app(value), ok);
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_invalidateMeasurements(
    JNIEnv *env, jobject self, jlong value) {
  (void)self;
  check(env, app(value), eidos_ui_invalidate_measurements(app(value)));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_readHorizontalOverflow(
    JNIEnv *env, jobject self, jlong value, jfloatArray edges) {
  (void)self;
  EidosHorizontalOverflow overflow;
  if (!eidos_ui_horizontal_overflow(app(value), &overflow)) {
    check(env, app(value), 0);
    return;
  }
  jfloat values[] = {overflow.left, overflow.right};
  (*env)->SetFloatArrayRegion(env, edges, 0, 2, values);
}
JNIEXPORT jfloat JNICALL Java_dev_eidos_EidosViewHost_layout(
    JNIEnv *env, jobject self, jlong value, jfloat width, jfloat height) {
  jclass cls = (*env)->GetObjectClass(env, self);
  if (!cls)
    return -1;
  Context context = {env, self,
                     (*env)->GetMethodID(env, cls, "measure", "(IFF)[F")};
  if (!context.measure)
    return -1;
  jmethodID apply = (*env)->GetMethodID(env, cls, "frames", "([I[F)V");
  if (!apply)
    return -1;
  EidosFrames batch = {0};
  EidosUiSize size = {width, height};
  check(env, app(value), height < 0
      ? eidos_ui_layout_intrinsic(app(value), width, measure, &context, &batch, &size)
      : eidos_ui_layout(app(value), width, height, measure, &context, &batch));
  if ((*env)->ExceptionCheck(env) || !batch.len)
    return size.height;
  if (batch.len > INT32_MAX / 4) {
    fail(env, "Too many frames");
    return -1;
  }
  jintArray ids = (*env)->NewIntArray(env, (jsize)batch.len);
  if (!ids)
    return -1;
  jfloatArray frames = (*env)->NewFloatArray(env, (jsize)batch.len * 4);
  if (!frames)
    return -1;
  jint *iddata = (*env)->GetIntArrayElements(env, ids, NULL);
  if (!iddata)
    return -1;
  jfloat *data = (*env)->GetFloatArrayElements(env, frames, NULL);
  if (!data) {
    (*env)->ReleaseIntArrayElements(env, ids, iddata, JNI_ABORT);
    return -1;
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
  return size.height;
}

JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_scroll(
    JNIEnv *env, jobject self, jlong value, jint id, jdouble offset,
    jfloat width, jfloat height) {
  (void)self;
  check(env, app(value),
        eidos_ui_scroll(app(value), (uint32_t)id, offset, width, height));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_pointer(
    JNIEnv *env, jobject self, jlong value, jint id, jint phase, jlong pointer,
    jfloat x, jfloat y, jint buttons, jint modifiers) {
  (void)self;
  check(env, app(value),
        eidos_ui_pointer(app(value), (uint32_t)id, (uint32_t)phase,
                         (uint64_t)pointer, x, y, (uint32_t)buttons,
                         (uint32_t)modifiers));
}

typedef struct {
  JavaVM *vm;
  jweak host;
  jmethodID schedule;
} WakeContext;
static void wake_ui(void *context) {
  WakeContext *wake = context;
  JNIEnv *env = NULL;
  int attached = (*wake->vm)->GetEnv(wake->vm, (void **)&env,
                                     JNI_VERSION_1_6) == JNI_EDETACHED;
  if (attached &&
      (*wake->vm)->AttachCurrentThread(wake->vm, &env, NULL) != JNI_OK)
    return;
  if (!env)
    return;
  jobject host = (*env)->NewLocalRef(env, wake->host);
  if (host) {
    (*env)->CallVoidMethod(env, host, wake->schedule);
    (*env)->DeleteLocalRef(env, host);
  }
  if (attached)
    (*wake->vm)->DetachCurrentThread(wake->vm);
}
JNIEXPORT jlong JNICALL Java_dev_eidos_EidosViewHost_setWake(JNIEnv *env,
                                                             jobject self,
                                                             jlong value) {
  WakeContext *wake = calloc(1, sizeof(*wake));
  if (!wake) {
    fail(env, "Could not allocate native wake context");
    return 0;
  }
  (*env)->GetJavaVM(env, &wake->vm);
  wake->host = (*env)->NewWeakGlobalRef(env, self);
  jclass cls = (*env)->GetObjectClass(env, self);
  wake->schedule =
      cls ? (*env)->GetMethodID(env, cls, "scheduleDispatch", "()V") : NULL;
  if (cls)
    (*env)->DeleteLocalRef(env, cls);
  if (!wake->host || !wake->schedule) {
    if (wake->host)
      (*env)->DeleteWeakGlobalRef(env, wake->host);
    free(wake);
    return 0;
  }
  int ok = eidos_ui_set_waker(app(value), wake_ui, wake);
  check(env, app(value), ok);
  if (!ok) {
    (*env)->DeleteWeakGlobalRef(env, wake->host);
    free(wake);
    return 0;
  }
  return (jlong)(intptr_t)wake;
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_clearWake(JNIEnv *env,
                                                              jobject self,
                                                              jlong value,
                                                              jlong handle) {
  (void)self;
  check(env, app(value), eidos_ui_clear_waker(app(value)));
  WakeContext *wake = (WakeContext *)(intptr_t)handle;
  if (wake) {
    (*env)->DeleteWeakGlobalRef(env, wake->host);
    free(wake);
  }
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_dispatch(JNIEnv *env,
                                                             jobject self,
                                                             jlong value) {
  (void)self;
  check(env, app(value), eidos_ui_dispatch(app(value)));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_lifecycle(JNIEnv *env,
                                                              jobject self,
                                                              jlong value,
                                                              jint event) {
  (void)self;
  check(env, app(value), eidos_ui_lifecycle(app(value), event));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_invalidateNode(JNIEnv *env,
                                                                   jobject self,
                                                                   jlong value,
                                                                   jint id) {
  (void)self;
  check(env, app(value), eidos_ui_invalidate_node(app(value), id));
}
JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_extensionEvent(
    JNIEnv *env, jobject self, jlong value, jint id, jbyteArray payload) {
  (void)self;
  if (!payload) {
    fail(env, "Missing extension event payload");
    return;
  }
  jsize len = (*env)->GetArrayLength(env, payload);
  jbyte *data = len ? (*env)->GetByteArrayElements(env, payload, NULL) : NULL;
  if (len && !data)
    return;
  check(env, app(value),
        eidos_ui_extension_event(app(value), id,
                                 (EidosBytes){(uint8_t *)data, (size_t)len}));
  if (data)
    (*env)->ReleaseByteArrayElements(env, payload, data, JNI_ABORT);
}

JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_serviceResult(
    JNIEnv *env, jobject self, jlong value, jint id, jint status, jbyteArray payload) {
  (void)self;
  if (!payload) {
    fail(env, "Missing service result payload");
    return;
  }
  jsize len = (*env)->GetArrayLength(env, payload);
  jbyte *data = len ? (*env)->GetByteArrayElements(env, payload, NULL) : NULL;
  if (len && !data)
    return;
  check(env, app(value), eidos_ui_service_result(app(value), (uint32_t)id,
      (uint32_t)status, (EidosBytes){(const uint8_t *)data, (size_t)len}));
  if (data)
    (*env)->ReleaseByteArrayElements(env, payload, data, JNI_ABORT);
}

JNIEXPORT jbyteArray JNICALL Java_dev_eidos_EidosViewHost_identifier(
    JNIEnv *env, jobject self, jlong value) {
  (void)self;
  return bytes(env, eidos_ui_identifier(app(value)));
}

JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_environmentSnapshot(
    JNIEnv *env, jobject self, jlong value, jbyteArray payload) {
  (void)self;
  if (!payload || (*env)->GetArrayLength(env, payload) != 12) {
    fail(env, "Invalid environment snapshot");
    return;
  }
  uint8_t data[12];
  (*env)->GetByteArrayRegion(env, payload, 0, 12, (jbyte *)data);
  if ((*env)->ExceptionCheck(env)) return;
  check(env, app(value), eidos_ui_environment(app(value), (EidosBytes){data, 12}));
}

JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_focusSnapshot(
    JNIEnv *env, jobject self, jlong value, jbyteArray payload) {
  (void)self;
  if (!payload || (*env)->GetArrayLength(env, payload) != 12) {
    fail(env, "Invalid focus snapshot"); return;
  }
  uint8_t data[12];
  (*env)->GetByteArrayRegion(env, payload, 0, 12, (jbyte *)data);
  if ((*env)->ExceptionCheck(env)) return;
  check(env, app(value), eidos_ui_focus(app(value), (EidosBytes){data, 12}));
}

JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_shortcutSnapshot(
    JNIEnv *env, jobject self, jlong value, jbyteArray payload) {
  (void)self;
  if (!payload || (*env)->GetArrayLength(env,payload)!=16) {fail(env,"Invalid shortcut invocation");return;}
  uint8_t data[16];(*env)->GetByteArrayRegion(env,payload,0,16,(jbyte*)data);
  if ((*env)->ExceptionCheck(env))return;
  check(env,app(value),eidos_ui_shortcut(app(value),(EidosBytes){data,16}));
}

JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_menuSnapshot(JNIEnv *env,jobject self,jlong value,jbyteArray data) {
  (void)self;if(!data||(*env)->GetArrayLength(env,data)!=32){fail(env,"Invalid menu event");return;}
  uint8_t bytes[32];(*env)->GetByteArrayRegion(env,data,0,32,(jbyte*)bytes);
  if(!(*env)->ExceptionCheck(env))check(env,app(value),eidos_ui_menu(app(value),(EidosBytes){bytes,32}));
}
JNIEXPORT jlong JNICALL Java_dev_eidos_NativeWindows_claim(JNIEnv *env,jclass cls,jlong token){(void)env;(void)cls;return (jlong)(intptr_t)eidos_window_claim((uint64_t)token);}
JNIEXPORT jlong JNICALL Java_dev_eidos_NativeWindows_token(JNIEnv *env,jclass cls,jlong value){(void)env;(void)cls;return (jlong)eidos_ui_window_token(app(value));}
JNIEXPORT void JNICALL Java_dev_eidos_NativeWindows_event(JNIEnv *env,jclass cls,jlong token,jint event){(void)env;(void)cls;eidos_window_event((uint64_t)token,(uint32_t)event);}
JNIEXPORT void JNICALL Java_dev_eidos_NativeWindows_capabilities(JNIEnv *env,jclass cls,jlong value,jint flags){(void)cls;uint8_t bytes[8]={1,0,0,0,(uint8_t)flags,0,0,0};check(env,app(value),eidos_ui_host_capabilities(app(value),(EidosBytes){bytes,8}));}

JNIEXPORT void JNICALL Java_dev_eidos_EidosViewHost_interactionSnapshot(JNIEnv *env,jobject self,jlong value,jint channel,jbyteArray payload,jint length){
  (void)self;if(!payload||length<0||length>(*env)->GetArrayLength(env,payload)){fail(env,"Invalid interaction length");return;}
  if((channel==0&&length!=72)||(channel==1&&length!=56)||(channel==2&&(length<32||length>16782000))||channel<0||channel>2){fail(env,"Invalid interaction event");return;}
  jbyte *data=(*env)->GetByteArrayElements(env,payload,NULL);if(!data)return;
  EidosBytes bytes={(const uint8_t*)data,(size_t)length};
  int32_t result=channel==0?eidos_ui_pointer_v2(app(value),bytes):channel==1?eidos_ui_gesture(app(value),bytes):eidos_ui_transfer(app(value),bytes);
  (*env)->ReleaseByteArrayElements(env,payload,data,JNI_ABORT);check(env,app(value),result);
}
