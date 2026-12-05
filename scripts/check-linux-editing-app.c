#define _POSIX_C_SOURCE 200809L
#define EIDOS_EXTERNAL_HOST
#include EIDOS_LINUX_MAIN
#include <assert.h>
#include <unistd.h>
static void events(void){for(unsigned i=0;i<1000&&g_main_context_pending(NULL);i++)g_main_context_iteration(NULL,FALSE);}
static GtkWidget *named(EidosHost*h,const char*text){GHashTableIter i;gpointer v;g_hash_table_iter_init(&i,h->nodes);while(g_hash_table_iter_next(&i,NULL,&v)){GtkWidget*w=((Node*)v)->widget;const char*s=GTK_IS_LABEL(w)?gtk_label_get_text(GTK_LABEL(w)):GTK_IS_BUTTON(w)?gtk_button_get_label(GTK_BUTTON(w)):NULL;if(s&&!strcmp(s,text))return w;}return NULL;}
static void wait_label(EidosHost*h,const char*text){gint64 end=g_get_monotonic_time()+2000000;while(!named(h,text)&&g_get_monotonic_time()<end){events();g_usleep(1000);}assert(named(h,text));}
static void click(EidosHost*h,const char*text){GtkWidget*w=named(h,text);assert(w);g_signal_emit_by_name(w,"clicked");events();}
static Node *extension(EidosHost*h,void(*update)(void*,EidosBytes),guint index){GHashTableIter i;gpointer v;g_hash_table_iter_init(&i,h->nodes);while(g_hash_table_iter_next(&i,NULL,&v)){Node*n=v;if(n->kind==EIDOS_UI_EXTENSION&&n->extension.update==update){if(!index--)return n;}}return NULL;}
int main(int argc,char**argv){assert(argc==2);alarm(15);gtk_init();application_manager=gtk_application_new("dev.eidos.editingfixture",G_APPLICATION_NON_UNIQUE);GError*error=NULL;assert(g_application_register(G_APPLICATION(application_manager),NULL,&error));window_attach(eidos_app_create());events();GtkWindow*window=gtk_application_get_windows(application_manager)->data;EidosHost*h=g_object_get_data(G_OBJECT(window),"eidos");assert(h);
  if(!strcmp(argv[1],"editor")){Node*n=extension(h,editor_update,0);assert(n);NativeEditor*e=n->extension.context;GtkTextIter first,last;gtk_text_buffer_get_iter_at_offset(e->buffer,&first,0);gtk_text_buffer_get_iter_at_offset(e->buffer,&last,5);gtk_text_buffer_select_range(e->buffer,&last,&first);wait_label(h,"Selection: 0..5");click(h,"Bold");assert(gtk_text_iter_has_tag(&first,g_ptr_array_index(e->tags,0)));click(h,"Replace document");GtkTextIter end;gtk_text_buffer_get_end_iter(e->buffer,&end);gtk_text_buffer_place_cursor(e->buffer,&end);gtk_text_buffer_begin_user_action(e->buffer);gtk_text_buffer_insert_at_cursor(e->buffer,"!",1);gtk_text_buffer_end_user_action(e->buffer);events();assert(strstr(gtk_label_get_text(GTK_LABEL(named(h,"Document text: Replaced from Rust.\nUnicode: 🦀 é 日本語!"))),"!"));click(h,"Toggle read only");wait_label(h,"Read only: true");editor_schedule(e);
  }else if(!strcmp(argv[1],"pickers")){Node*n=extension(h,picker_update,0);assert(n);NativePicker*p=NULL;GHashTableIter i;gpointer v;g_hash_table_iter_init(&i,h->nodes);while(g_hash_table_iter_next(&i,NULL,&v)){Node*t=v;if(t->kind==EIDOS_UI_EXTENSION&&t->extension.update==picker_update&&((NativePicker*)t->extension.context)->kind==1)p=t->extension.context;}assert(p);gtk_spin_button_set_value(GTK_SPIN_BUTTON(p->hour),11);wait_label(h,"Time: 11:30");click(h,"Working hours");gtk_spin_button_set_value(GTK_SPIN_BUTTON(p->hour),23);wait_label(h,"Time: 17:00");
  }else{
    assert(!strcmp(argv[1],"splits"));
    NativeDivider *d=NULL;
    GHashTableIter iter;gpointer item;g_hash_table_iter_init(&iter,h->nodes);
    GPtrArray *editors=g_ptr_array_new_with_free_func(g_object_unref);
    GPtrArray *texts=g_ptr_array_new_with_free_func(g_free);
    while(g_hash_table_iter_next(&iter,NULL,&item)){
      Node*n=item;
      if(n->kind!=EIDOS_UI_EXTENSION)continue;
      if(n->extension.update==divider_update && !((NativeDivider*)n->extension.context)->axis)d=n->extension.context;
      if(n->extension.update==editor_update){
        NativeEditor*e=n->extension.context;
        gtk_text_buffer_insert_at_cursor(e->buffer," [retained]",-1);
        GtkTextIter begin,end;gtk_text_buffer_get_bounds(e->buffer,&begin,&end);
        g_ptr_array_add(editors,g_object_ref(e->view));
        g_ptr_array_add(texts,gtk_text_buffer_get_text(e->buffer,&begin,&end,TRUE));
      }
    }
    assert(d&&editors->len==3);events();
    gint64 settle=g_get_monotonic_time()+200000;
    while(g_get_monotonic_time()<settle){events();g_usleep(1000);}
    GtkWidget*parent=gtk_widget_get_parent(d->view);
    double span=gtk_widget_get_width(parent)-8-d->first-d->second;
    assert(span>100);
    graphene_point_t zero={0,0},at;
    assert(gtk_widget_compute_point(d->view,parent,&zero,&at));
    double initial=at.x;
    divider_begin(GTK_GESTURE_DRAG(d->drag),4,4,d);
    // Exercise the production conversion against actual Taffy frame changes.
    divider_drag_point(d,24,4);events();
    assert(fabs(d->position-(initial+20-d->first)/span)<.0001);
    gint64 allocation_deadline=g_get_monotonic_time()+1000000;
    do {
      events();assert(gtk_widget_compute_point(d->view,parent,&zero,&at));
      if(fabs(at.x-initial)>10)break;
      g_usleep(1000);
    } while(g_get_monotonic_time()<allocation_deadline);
    assert(fabs(at.x-initial)>10);
    divider_drag_point(d,initial+44-at.x,4);events();
    assert(fabs(d->position-(initial+40-d->first)/span)<.0001);
    divider_cancel(d->drag,NULL,d);
    click(h,"Collapse first");click(h,"Restore panes");
    for(guint i=0;i<editors->len;i++){
      GtkWidget*view=g_ptr_array_index(editors,i);gboolean mounted=FALSE;
      g_hash_table_iter_init(&iter,h->nodes);
      while(g_hash_table_iter_next(&iter,NULL,&item))if(((Node*)item)->widget==view)mounted=TRUE;
      assert(mounted&&gtk_widget_get_parent(view));
      GtkTextBuffer*buffer=gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));GtkTextIter begin,end;
      gtk_text_buffer_get_bounds(buffer,&begin,&end);char*actual=gtk_text_buffer_get_text(buffer,&begin,&end,TRUE);
      assert(!strcmp(actual,g_ptr_array_index(texts,i)));g_free(actual);
    }
    g_ptr_array_unref(editors);g_ptr_array_unref(texts);
  }
  gtk_window_destroy(window);events();printf("PASS GTK %s Lab: real Rust callbacks, native value/selection edits and owned teardown\n",argv[1]);return 0;
}
