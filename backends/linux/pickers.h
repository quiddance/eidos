#pragma once
#include "controls.h"
typedef struct {
  GtkWidget *view, *hour, *minute, *dialog;
  GtkWindow *owner;
  EidosNativeEmit emit; void *context;
  guint64 revision;
  guint kind, value[3], minimum[3], maximum[3];
  gboolean updating;
} NativePicker;
static gboolean picker_date(guint y,guint m,guint d) { return y>=1601 && y<=9999 && g_date_valid_dmy(d,m,y); }
static guint64 picker_date_key(const guint *v) { return (guint64)v[0]*10000+v[1]*100+v[2]; }
static void picker_emit(NativePicker *p) {
  if(p->updating || !gtk_widget_is_sensitive(p->view)) return;
  guint8 bytes[20]; control_put(bytes,p->revision,8);
  for(guint i=0;i<(p->kind==0?3:1);i++) control_put(bytes+8+4*i,p->value[i],4);
  p->emit(p->context,(EidosBytes){bytes,p->kind==0?20:12});
}
static void picker_calendar(GtkCalendar *calendar,gpointer context) {
  NativePicker *p=context; if(p->updating)return;
  GDateTime *date=gtk_calendar_get_date(calendar);
  guint v[3]={g_date_time_get_year(date),g_date_time_get_month(date),g_date_time_get_day_of_month(date)}; g_date_time_unref(date);
  const guint *selected=v;
  if(picker_date_key(v)<picker_date_key(p->minimum))selected=p->minimum;
  if(picker_date_key(v)>picker_date_key(p->maximum))selected=p->maximum;
  memcpy(p->value,selected,sizeof(p->value));
  if(selected!=v){p->updating=TRUE;date=g_date_time_new_utc(selected[0],selected[1],selected[2],12,0,0);gtk_calendar_select_day(calendar,date);g_date_time_unref(date);p->updating=FALSE;}
  picker_emit(p);
}
static void picker_time(GtkSpinButton *spin,gpointer context) {
  (void)spin; NativePicker *p=context;if(p->updating)return;
  guint value=gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(p->hour))*60+gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(p->minute));
  p->value[0]=CLAMP(value,p->minimum[0],p->maximum[0]);p->updating=TRUE;
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(p->hour),p->value[0]/60);gtk_spin_button_set_value(GTK_SPIN_BUTTON(p->minute),p->value[0]%60);p->updating=FALSE;picker_emit(p);
}
static void picker_close(NativePicker *p) {
  if(p->owner){if(g_object_get_data(G_OBJECT(p->owner),"eidos-presentation")==p)g_object_set_data(G_OBJECT(p->owner),"eidos-presentation",NULL);g_object_remove_weak_pointer(G_OBJECT(p->owner),(gpointer *)&p->owner);p->owner=NULL;}
  if(p->dialog){GtkWidget *dialog=p->dialog;p->dialog=NULL;g_signal_handlers_disconnect_by_data(dialog,p);gtk_window_destroy(GTK_WINDOW(dialog));g_object_unref(dialog); }
}
static void picker_response(GtkDialog *dialog,int response,gpointer context) {
  NativePicker *p=context;
  if(response==GTK_RESPONSE_OK && gtk_widget_is_sensitive(p->view)){
    GdkRGBA rgba;gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(dialog),&rgba);
    p->value[0]=((guint)lround(CLAMP(rgba.red,0,1)*255)<<24)|((guint)lround(CLAMP(rgba.green,0,1)*255)<<16)|((guint)lround(CLAMP(rgba.blue,0,1)*255)<<8)|255;
    picker_close(p);picker_emit(p);return;
  }
  picker_close(p);
}
static void picker_color(GtkButton *button,gpointer context) {
  (void)button;NativePicker *p=context;GtkRoot *root=gtk_widget_get_root(p->view);
  if(p->dialog || !GTK_IS_WINDOW(root) || !gtk_window_is_active(GTK_WINDOW(root)) || !gtk_widget_is_sensitive(p->view) || g_object_get_data(G_OBJECT(root),"eidos-presentation"))return;
  p->owner=GTK_WINDOW(root);g_object_add_weak_pointer(G_OBJECT(root),(gpointer *)&p->owner);g_object_set_data(G_OBJECT(root),"eidos-presentation",p);
  p->dialog=gtk_color_chooser_dialog_new(gtk_button_get_label(GTK_BUTTON(p->view)),p->owner); g_object_ref(p->dialog);
  gtk_window_set_destroy_with_parent(GTK_WINDOW(p->dialog),TRUE);gtk_window_set_modal(GTK_WINDOW(p->dialog),TRUE);gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(p->dialog),FALSE);
  GdkRGBA rgba={(p->value[0]>>24)/255.f,((p->value[0]>>16)&255)/255.f,((p->value[0]>>8)&255)/255.f,1};gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(p->dialog),&rgba);
  g_signal_connect(p->dialog,"response",G_CALLBACK(picker_response),p);gtk_window_present(GTK_WINDOW(p->dialog));
}
static void picker_unmap(GtkWidget *widget,gpointer context){(void)widget;picker_close(context);}
static void picker_sensitive(GObject *object,GParamSpec *pspec,gpointer context){(void)object;(void)pspec;NativePicker*p=context;if(!gtk_widget_is_sensitive(p->view))picker_close(p);}
static void picker_update(void *context,EidosBytes bytes) {
  NativePicker *p=context;size_t size=p->kind==0?44:p->kind==1?20:12;
  ControlReader r={bytes.data,bytes.len,0,bytes.data && bytes.len==size};guint64 revision=control_integer(&r,8);guint values[9]={0};
  for(guint i=0;i<(size-8)/4;i++)values[i]=control_integer(&r,4);
  if(!r.valid || !revision)return;
  if(p->kind==0){for(guint i=0;i<3;i++)if(!picker_date(values[i*3],values[i*3+1],values[i*3+2]))return;if(picker_date_key(values)<picker_date_key(values+3)||picker_date_key(values)>picker_date_key(values+6))return;}
  else if(p->kind==1){if(values[0]>=1440||values[1]>values[0]||values[0]>values[2]||values[2]>=1440)return;}
  else if((values[0]&255)!=255)return;
  if(p->revision==revision)return;picker_close(p);p->updating=TRUE;p->revision=revision;
  if(p->kind==0){memcpy(p->value,values,12);memcpy(p->minimum,values+3,12);memcpy(p->maximum,values+6,12);GDateTime *date=g_date_time_new_utc(values[0],values[1],values[2],12,0,0);gtk_calendar_select_day(GTK_CALENDAR(p->view),date);g_date_time_unref(date);}
  else if(p->kind==1){p->value[0]=values[0];p->minimum[0]=values[1];p->maximum[0]=values[2];gtk_spin_button_set_value(GTK_SPIN_BUTTON(p->hour),values[0]/60);gtk_spin_button_set_value(GTK_SPIN_BUTTON(p->minute),values[0]%60);}
  else p->value[0]=values[0];p->updating=FALSE;
}
static EidosUiSize picker_measure(void *context, float width, float height) {
  NativePicker *p = context;
  int minimum, natural;
  gtk_widget_measure(p->view, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, &natural, NULL, NULL);
  float w = width >= 0 ? width : natural;
  gtk_widget_measure(p->view, GTK_ORIENTATION_VERTICAL, MAX((int)w, minimum),
                     NULL, &natural, NULL, NULL);
  return (EidosUiSize){w, height >= 0 ? height : natural};
}
static void picker_dispose(void *context){NativePicker*p=context;picker_close(p);g_signal_handlers_disconnect_by_data(p->view,p);if(p->hour)g_signal_handlers_disconnect_by_data(p->hour,p);if(p->minute)g_signal_handlers_disconnect_by_data(p->minute,p);g_free(p);}
static EidosNativeComponent picker_create(guint kind,const char *label,EidosBytes props,EidosNativeEmit emit,void *context){
  NativePicker*p=g_new0(NativePicker,1);p->kind=kind;p->emit=emit;p->context=context;
  if(kind==0){p->view=gtk_calendar_new();g_signal_connect(p->view,"day-selected",G_CALLBACK(picker_calendar),p);}
  else if(kind==1){p->view=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);p->hour=gtk_spin_button_new_with_range(0,23,1);p->minute=gtk_spin_button_new_with_range(0,59,1);gtk_box_append(GTK_BOX(p->view),p->hour);gtk_box_append(GTK_BOX(p->view),gtk_label_new(":"));gtk_box_append(GTK_BOX(p->view),p->minute);g_signal_connect(p->hour,"value-changed",G_CALLBACK(picker_time),p);g_signal_connect(p->minute,"value-changed",G_CALLBACK(picker_time),p);gtk_accessible_update_property(GTK_ACCESSIBLE(p->hour),GTK_ACCESSIBLE_PROPERTY_LABEL,"Hour",-1);gtk_accessible_update_property(GTK_ACCESSIBLE(p->minute),GTK_ACCESSIBLE_PROPERTY_LABEL,"Minute",-1);}
  else{p->view=gtk_button_new_with_label(label);gtk_button_set_use_underline(GTK_BUTTON(p->view),FALSE);g_signal_connect(p->view,"clicked",G_CALLBACK(picker_color),p);}
  gtk_accessible_update_property(GTK_ACCESSIBLE(p->view),GTK_ACCESSIBLE_PROPERTY_LABEL,label,-1);g_signal_connect(p->view,"unmap",G_CALLBACK(picker_unmap),p);g_signal_connect(p->view,"notify::sensitive",G_CALLBACK(picker_sensitive),p);picker_update(p,props);
  return(EidosNativeComponent){p->view,p,picker_update,picker_measure,picker_dispose,NULL,NULL};
}
#define PICKER_FACTORY(name,kind) static EidosNativeComponent name(const char*l,EidosBytes b,EidosNativeEmit e,EidosNativeInvalidate i,void*c){(void)i;return picker_create(kind,l,b,e,c);}
PICKER_FACTORY(builtin_date,0)
PICKER_FACTORY(builtin_time,1)
PICKER_FACTORY(builtin_color,2)
#undef PICKER_FACTORY
