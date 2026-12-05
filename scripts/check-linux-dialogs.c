#define main previous_service_checks
#include "check-linux-services.c"
#undef main
static GByteArray *prompt(const char *title,const char *message,const char *accept,const char *cancel) {
  GByteArray *bytes=g_byte_array_new(); const uint8_t version[]={1,0,0,0}; g_byte_array_append(bytes,version,4);
  const char *strings[]={title,message,accept,cancel};
  for(unsigned i=0;i<4;++i) {
    uint32_t length=strlen(strings[i]); uint8_t word[4];
    for(unsigned j=0;j<4;++j) word[j]=(uint8_t)(length>>(8*j));
    g_byte_array_append(bytes,word,4); g_byte_array_append(bytes,(const uint8_t *)strings[i],length);
  }
  return bytes;
}
static GtkWindow *owned_window(void *data) { return GTK_WINDOW(data); }
int main(int argc,char **argv) {
  (void)argv;
  GByteArray *wire=prompt("Owned prompt","line\n\t\342\200\250","Save & close","file_name");
  EidosServiceRequest decoded={0}; decoded.kind=10;
  assert(service_prompt_decode(&decoded,(EidosBytes){wire->data,wire->len}));
  for(unsigned i=0;i<4;++i) g_free(decoded.prompt_text[i]);
  assert(!service_prompt_decode(&decoded,(EidosBytes){NULL,wire->len}));
  if(argc==1) { g_byte_array_unref(wire); puts("PASS GTK dialog wire"); return 0; }
  gtk_init(); GtkWidget *window=gtk_window_new(); gtk_window_present(GTK_WINDOW(window));
  gint64 deadline=g_get_monotonic_time()+3000000;
  while(!gtk_window_is_active(GTK_WINDOW(window)) && g_get_monotonic_time()<deadline) {
    while(g_main_context_iteration(NULL,FALSE)) {} g_usleep(1000);
  }
  if(!gtk_window_is_active(GTK_WINDOW(window))) { gtk_window_destroy(GTK_WINDOW(window)); puts("BLOCKED: native activation refused"); return 2; }
  EidosServices *s=services_create((EidosUi *)1,gdk_display_get_default(),g_main_context_default(),notify,ready,owned_window,window);
  for(unsigned mode=0;mode<3;++mode) {
    EidosCommand command={0}; command.op=EIDOS_SERVICE_REQUEST; command.id=mode+1; command.kind=10;
    command.text=(EidosBytes){wire->data,wire->len}; received_id=0; services_command(s,&command);
    EidosServiceRequest *request=g_hash_table_lookup(s->requests,GUINT_TO_POINTER(command.id));
    deadline=g_get_monotonic_time()+3000000;
    while(!request->prompt && g_get_monotonic_time()<deadline) g_main_context_iteration(NULL,FALSE);
    assert(request->prompt);
    EidosServiceRequest lease={0}; assert(!service_presentation_acquire(&lease,GTK_WINDOW(window)));
    if(mode==2) { g_cancellable_cancel(request->cancel); service_prompt_cancel(request); }
    else {
      G_GNUC_BEGIN_IGNORE_DEPRECATIONS
      gtk_dialog_response(GTK_DIALOG(request->prompt),mode?GTK_RESPONSE_CANCEL:GTK_RESPONSE_ACCEPT);
      G_GNUC_END_IGNORE_DEPRECATIONS
    }
    while(g_main_context_iteration(NULL,FALSE)) {}
    if(mode<2) { gsize length; const uint8_t *value=g_bytes_get_data(received,&length); assert(received_id==mode+1 && received_status==0 && length==4 && value[0]==(mode==0)); }
    else assert(received_id==0);
    assert(!g_object_get_data(G_OBJECT(window),"eidos-presentation"));
  }
  services_close(s); gtk_window_destroy(GTK_WINDOW(window)); g_byte_array_unref(wire);
  puts("PASS GTK dialogs: native response, dismiss, cancellation and shared owner lease");
  return 0;
}
