#define _POSIX_C_SOURCE 200809L
#include "../backends/linux/editor.h"
#include "../backends/linux/pickers.h"
#include "../backends/linux/divider.h"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
static GBytes *observed;
static guint emissions;
static void emit(void *context,EidosBytes bytes){(void)context;g_clear_pointer(&observed,g_bytes_unref);observed=g_bytes_new(bytes.data,bytes.len);emissions++;}
static void invalidate(void *context){(void)context;}
static void pump(void){while(g_main_context_pending(NULL))g_main_context_iteration(NULL,FALSE);}
static GByteArray *document(const char *text,guint32 start,guint32 end,guint64 revision){size_t n=strlen(text);GByteArray*b=g_byte_array_sized_new(44+n+16);g_byte_array_set_size(b,44+n+16);memset(b->data,0,b->len);control_put(b->data,revision,8);control_put(b->data+20,start,4);control_put(b->data+24,end,4);control_put(b->data+28,UINT32_MAX,4);control_put(b->data+32,UINT32_MAX,4);control_put(b->data+36,n,4);control_put(b->data+40,1,4);memcpy(b->data+44,text,n);control_put(b->data+44+n,0,4);control_put(b->data+48+n,1,4);control_put(b->data+52+n,1,4);return b;}
int main(void){alarm(15);gtk_init();GByteArray *props=document("A😀\nZ",1,3,1);EditorDocument parsed;assert(editor_parse((EidosBytes){props->data,props->len},&parsed));editor_document_clear(&parsed);control_put(props->data+20,2,4);assert(!editor_parse((EidosBytes){props->data,props->len},&parsed));control_put(props->data+20,1,4);
  EidosNativeComponent component=builtin_editor("Document",(EidosBytes){props->data,props->len},emit,invalidate,NULL);g_object_ref_sink(component.widget);NativeEditor*editor=component.context;
  GtkTextIter end;gtk_text_buffer_get_end_iter(editor->buffer,&end);gtk_text_buffer_begin_user_action(editor->buffer);gtk_text_buffer_insert(editor->buffer,&end,"!",1);gtk_text_buffer_end_user_action(editor->buffer);pump();assert(emissions&&observed);
  gsize length;const guint8 *bytes=g_bytes_get_data(observed,&length);assert(length>=44);guint before=emissions;component.update(component.context,(EidosBytes){props->data,props->len});pump();assert(emissions==before);
  gtk_text_buffer_get_end_iter(editor->buffer,&end);gtk_text_buffer_place_cursor(editor->buffer,&end);g_signal_emit_by_name(editor->view,"preedit-changed","é");pump();bytes=g_bytes_get_data(observed,&length);assert(bytes[28]!=255);g_signal_emit_by_name(editor->view,"preedit-changed","");pump();bytes=g_bytes_get_data(observed,&length);assert(bytes[28]==255);
  control_put(props->data,2,8);control_put(props->data+16,1,4);component.update(component.context,(EidosBytes){props->data,props->len});assert(!gtk_text_view_get_editable(GTK_TEXT_VIEW(editor->view)));
  editor_schedule(editor);component.dispose(component.context);g_object_unref(component.widget);pump();g_byte_array_unref(props);g_clear_pointer(&observed,g_bytes_unref);
  assert(picker_date(2000,2,29)&&!picker_date(1900,2,29));
  guint8 time[20]={0};control_put(time,1,8);control_put(time+8,720,4);control_put(time+12,600,4);control_put(time+16,800,4);EidosNativeComponent picker=builtin_time("Time",(EidosBytes){time,sizeof(time)},emit,invalidate,NULL);g_object_ref_sink(picker.widget);NativePicker*p=picker.context;gtk_spin_button_set_value(GTK_SPIN_BUTTON(p->hour),23);assert(p->value[0]==800);picker.dispose(picker.context);g_object_unref(picker.widget);
  puts("PASS GTK editing native: UTF16 validation, native buffer edits/tags, same-revision ownership, synthetic preedit boundary, queued disposal, civil date and time bounds; hardware IME not exercised");return 0;
}
