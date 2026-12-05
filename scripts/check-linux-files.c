#define main previous_service_checks
#include "check-linux-services.c"
#undef main
static EidosServiceRequest *file_request(EidosServices *s, const char *path, uint32_t kind) {
  EidosServiceRequest *r = g_new0(EidosServiceRequest, 1);
  r->services = services_ref(s); r->kind = kind; r->working = TRUE;
  r->cancel = g_cancellable_new(); r->file = g_file_new_for_path(path);
  return r;
}
static void file_work(EidosServiceRequest *r) {
  GTask *task = g_task_new(NULL, r->cancel, NULL, NULL);
  service_file_worker(task, NULL, r, r->cancel);
  g_object_unref(task);
}
int main(void) {
  assert(previous_service_checks() == 0);
  GError *error = NULL;
  char *directory = g_dir_make_tmp("eidos-file-io-XXXXXX", &error); assert(directory && !error);
  char *path = g_build_filename(directory, "sample.bin", NULL);
  const uint8_t original[] = {0, 255, 2, 3};
  assert(g_file_set_contents(path, (const char *)original, sizeof(original), &error));
  EidosServices *s = services_create((EidosUi *)1, gdk_display_get_default(),
      g_main_context_default(), notify, ready, NULL, NULL);
  EidosServiceRequest *r = file_request(s, path, EIDOS_SERVICE_OPEN_FILE);
  r->maximum = sizeof(original); file_work(r);
  gsize size; const uint8_t *data = g_bytes_get_data(r->result, &size);
  assert(r->status == EIDOS_SERVICE_OK && size == 18 && !memcmp(data + 14, original, sizeof(original)));
  service_request_free(r);
  r = file_request(s, path, EIDOS_SERVICE_OPEN_FILE); r->maximum = sizeof(original) - 1;
  file_work(r); assert(r->status == EIDOS_SERVICE_FAILED); service_request_free(r);
  r = file_request(s, path, EIDOS_SERVICE_EXPORT_FILE);
  const uint8_t replacement[] = {9, 0, 8};
  r->operand = g_bytes_new(replacement, sizeof(replacement)); file_work(r);
  assert(r->status == EIDOS_SERVICE_OK); service_request_free(r);
  r = file_request(s, path, EIDOS_SERVICE_EXPORT_FILE); r->operand = g_bytes_new("x", 1);
  g_cancellable_cancel(r->cancel); file_work(r); service_request_free(r);
  char *actual = NULL;
  assert(g_file_get_contents(path, &actual, &size, &error));
  assert(size == sizeof(replacement) && !memcmp(actual, replacement, size)); g_free(actual);
  for (size_t i = 0; i < 7; ++i) {
    const char *names[] = {"CON.txt", "LPT1", "COM¹", "bad:name", "name.", "name ", ".."};
    assert(!file_export_name(names[i]));
  }
  assert(file_selected_name("valid:linux.bin"));
  EidosServiceRequest decoded = {0}; decoded.kind = EIDOS_SERVICE_OPEN_FILE;
  const uint8_t invalid[] = {0, 0, 0, 0};
  assert(!service_file_decode(&decoded, (EidosBytes){invalid, sizeof(invalid)}));
  assert(!service_file_decode(&decoded, (EidosBytes){NULL, EIDOS_FILE_LIMIT + 260}));
  services_close(s);
  while (g_main_context_iteration(NULL, FALSE)) {}
  assert(g_remove(path) == 0 && g_rmdir(directory) == 0); g_free(path); g_free(directory);
  g_print("PASS GTK file wire and IO: binary snapshot, byte bound, atomic export, cancelled write, portable names\n");
  return 0;
}
