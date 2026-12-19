#define _POSIX_C_SOURCE 200809L
#define EIDOS_EXTERNAL_HOST
#include EIDOS_LINUX_MAIN
#include <assert.h>
#include <stdio.h>
int main(void) {
  alarm(10);
  EidosHost fake_host = {0};
  fake_host.applying = 1;
  EidosInteractions queue = {0};
  queue.host = &fake_host;
  queue.canvases = g_hash_table_new(g_direct_hash, g_direct_equal);
  InteractionCanvas canvases[2] = {{0}};
  for (unsigned i = 0; i < 2; i++) {
    InteractionCanvas *c = &canvases[i];
    c->owner = &queue;
    c->id = i + 1;
    c->contacts =
        g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    c->delivered =
        g_hash_table_new_full(g_int64_hash, g_int64_equal, g_free, NULL);
    c->controllers = g_ptr_array_new();
    uint64_t *delivered = g_new(uint64_t, 1);
    *delivered = 100 + i;
    g_hash_table_add(c->delivered, delivered);
    g_hash_table_insert(queue.canvases, GUINT_TO_POINTER(c->id), c);
  }
  /* Momentum scroll can arrive without a position over a canvas. */
  InteractionCanvas *canvas = &canvases[0];
  GtkEventControllerMotion *motion =
      GTK_EVENT_CONTROLLER_MOTION(gtk_event_controller_motion_new());
  GtkEventControllerScroll *wheel = GTK_EVENT_CONTROLLER_SCROLL(
      gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES));
  interaction_enter(motion, 21, 34, canvas);
  interaction_motion(motion, NAN, INFINITY, canvas);
  g_assert_false(interaction_wheel(wheel, 1.5, -2, canvas));
  canvas->flags = 1;
  g_assert_true(interaction_wheel(wheel, 1.5, -2, canvas));
  canvas->flags = 0;
  interaction_pointer(canvas, NULL, 6, 0, NAN, NAN, 1.5, -2);
  interaction_pointer(canvas, NULL, 6, 0, 0, 0, INFINITY, 1);
  assert(queue.events.length == 3);
  uint8_t expected[16];
  interaction_float(expected, 21);
  interaction_float(expected + 4, 34);
  interaction_float(expected + 8, 1.5);
  interaction_float(expected + 12, -2);
  while (!g_queue_is_empty(&queue.events)) {
    InteractionEvent *event = g_queue_pop_head(&queue.events);
    assert(interaction_get(event->bytes + 8, 4) == 6);
    assert(!memcmp(event->bytes + 32, expected, 8));
    assert(!memcmp(event->bytes + 56, expected + 8, 8));
    g_free(event);
  }
  g_object_unref(wheel);
  g_object_unref(motion);
  for (unsigned i = 0; i < 1000; i++)
    interaction_pointer(&canvases[i % 2], NULL, 6, 0, 0, 0, 0, 1);
  assert(queue.events.length <= 256 && queue.overflow &&
         canvases[0].cancel_pending && canvases[1].cancel_pending);
  assert(g_hash_table_size(canvases[0].delivered) == 1 &&
         g_hash_table_size(canvases[1].delivered) == 1);
  g_queue_clear_full(&queue.events, g_free);
  g_hash_table_unref(queue.canvases);
  for (unsigned i = 0; i < 2; i++) {
    g_hash_table_unref(canvases[i].contacts);
    g_hash_table_unref(canvases[i].delivered);
    g_ptr_array_unref(canvases[i].controllers);
  }

  uint32_t kind = 0;
  const uint8_t text[] = {1, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 'a', 'b', 'c'};
  assert(transfer_body(text, sizeof(text), &kind) && kind == 1);
  uint8_t bad[sizeof(text)];
  memcpy(bad, text, sizeof(text));
  bad[13] = 0;
  assert(!transfer_body(bad, sizeof(bad), &kind));
  assert(transfer_name((const uint8_t *)"file_name.txt", 13, TRUE));
  assert(!transfer_name((const uint8_t *)"CON.txt", 7, TRUE));
  assert(transfer_name((const uint8_t *)"colon:name", 10, FALSE));
  assert(!transfer_name((const uint8_t *)"../x", 4, FALSE));
  GCancellable *cancel = g_cancellable_new();
  GInputStream *stream = g_memory_input_stream_new_from_data("abcd", 4, NULL);
  GByteArray *out = g_byte_array_new();
  uint32_t error = 0;
  assert(!transfer_read_stream(stream, out, 3, cancel, &error) && error == 4);
  g_object_unref(stream);
  g_byte_array_set_size(out, 0);
  error = 0;
  stream = g_memory_input_stream_new_from_data("abc", 3, NULL);
  assert(transfer_read_stream(stream, out, 3, cancel, &error) && !error &&
         out->len == 3);
  g_object_unref(stream);
  g_cancellable_cancel(cancel);
  stream = g_memory_input_stream_new_from_data("abc", 3, NULL);
  g_byte_array_set_size(out, 0);
  error = 0;
  assert(!transfer_read_stream(stream, out, 3, cancel, &error) && error == 5);
  g_object_unref(stream);
  g_byte_array_unref(out);
  g_object_unref(cancel);
  GError *native_error = NULL;
  char *directory = g_dir_make_tmp("eidos-transfer-peer-XXXXXX", &native_error);
  assert(directory && !native_error);
  char *fifo = g_build_filename(directory, "owned-fifo", NULL);
  assert(mkfifo(fifo, 0600) == 0);
  char *uri = g_filename_to_uri(fifo, NULL, &native_error);
  assert(uri && !native_error);
  TransferTarget target = {0};
  target.max_bytes = 32;
  target.max_files = 1;
  TransferLoad load = {0};
  load.target = &target;
  load.kind = 2;
  load.cancel = g_cancellable_new();
  load.stream = g_memory_input_stream_new_from_data(uri, strlen(uri), NULL);
  GTask *task = g_task_new(NULL, load.cancel, NULL, NULL);
  g_task_set_task_data(task, &load, NULL);
  g_task_run_in_thread_sync(task, transfer_load_worker);
  assert(load.error == 1);
  g_object_unref(task);
  g_object_unref(load.stream);
  g_object_unref(load.cancel);
  if (load.result)
    g_byte_array_unref(load.result);
  g_unlink(fifo);
  g_rmdir(directory);
  g_free(uri);
  g_free(fifo);
  g_free(directory);
  alarm(0);
  puts("PASS GTK transfer native: strict text/name parsing, exact EOF limit, "
       "cancellation and bounded stream reads");
  return 0;
}
