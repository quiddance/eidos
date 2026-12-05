/* Appended only to the generated owned fixture's JNI bridge. */
JNIEXPORT jbyteArray JNICALL Java_dev_eidos_FileWorkbenchInstrumentation_capture(
    JNIEnv *env, jclass cls, jlong value, jint kind) {
  (void)cls;
  EidosCommands commands = {0};
  check(env, app(value), eidos_ui_updates(app(value), &commands));
  if ((*env)->ExceptionCheck(env)) return NULL;
  for (size_t i = 0; i < commands.len; ++i) {
    const EidosCommand *command = commands.data + i;
    if (command->op != EIDOS_SERVICE_REQUEST || command->kind != (uint32_t)kind) continue;
    if (command->text.len > 16 * 1024 * 1024 + 259) { fail(env, "Oversized fixture request"); return NULL; }
    jbyteArray result = (*env)->NewByteArray(env, (jsize)(command->text.len + 4));
    if (!result) return NULL;
    uint32_t id = command->id;
    jbyte header[4] = {(jbyte)id, (jbyte)(id >> 8), (jbyte)(id >> 16), (jbyte)(id >> 24)};
    (*env)->SetByteArrayRegion(env, result, 0, 4, header);
    if (command->text.len) (*env)->SetByteArrayRegion(env, result, 4, (jsize)command->text.len, (const jbyte *)command->text.data);
    return result;
  }
  fail(env, "Missing real Rust file request");
  return NULL;
}
