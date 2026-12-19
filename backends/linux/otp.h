#pragma once

// GtkEntry keeps the editable buffer, IME, clipboard and accessibility role.
// Replace only its snapshot and map pointer positions to the grouped cells.
typedef struct {
  guint32 ends;
  int count, gaps;
} OtpCells;
typedef struct {
  GtkEntry parent;
  OtpCells cells;
  int anchor;
  gboolean filtering;
} EidosOtp;
typedef GtkEntryClass EidosOtpClass;
G_DEFINE_TYPE(EidosOtp, eidos_otp, GTK_TYPE_ENTRY)

static gboolean otp_end(const OtpCells *otp, int i) {
  return (otp->ends & (1u << i)) != 0;
}
static double otp_gap(GtkWidget *widget, const OtpCells *otp) {
  return MIN(12., gtk_widget_get_width(widget) / (2. * otp->count));
}
static double otp_cell(GtkWidget *widget, const OtpCells *otp) {
  return (gtk_widget_get_width(widget) - otp_gap(widget, otp) * otp->gaps) /
         otp->count;
}
static int otp_offset(EidosOtp *otp, double x) {
  double cell = otp_cell(GTK_WIDGET(otp), &otp->cells);
  double gap = otp_gap(GTK_WIDGET(otp), &otp->cells);
  int length = gtk_entry_get_text_length(GTK_ENTRY(otp));
  for (int i = 0; i < length; ++i) {
    if (x < cell / 2) return i;
    x -= cell + (otp_end(&otp->cells, i) ? gap : 0);
  }
  return length;
}
static void otp_begin(GtkGestureDrag *drag, double x, double y, gpointer data) {
  (void)y;
  EidosOtp *otp = data;
  gtk_gesture_set_state(GTK_GESTURE(drag), GTK_EVENT_SEQUENCE_CLAIMED);
  gtk_widget_grab_focus(GTK_WIDGET(otp));
  otp->anchor = otp_offset(otp, x);
  gtk_editable_set_position(GTK_EDITABLE(otp), otp->anchor);
}
static void otp_drag(GtkGestureDrag *drag, double dx, double dy, gpointer data) {
  (void)dy;
  EidosOtp *otp = data;
  double x, y;
  if (gtk_gesture_drag_get_start_point(drag, &x, &y))
    gtk_editable_select_region(GTK_EDITABLE(otp), otp->anchor, otp_offset(otp, x + dx));
}
static void otp_insert(GtkEditable *editor, const char *input, int len,
                       int *position, gpointer data) {
  EidosOtp *otp = data;
  if (otp->filtering) return;
  if (len < 0) len = strlen(input);
  char digits[32];
  int size = 0, room = otp->cells.count - gtk_entry_get_text_length(GTK_ENTRY(otp));
  for (int i = 0; i < len && size < room; ++i)
    if (g_ascii_isdigit(input[i])) digits[size++] = input[i];
  if (size == len) return;
  g_signal_stop_emission_by_name(editor, "insert-text");
  if (size) {
    otp->filtering = TRUE;
    gtk_editable_insert_text(editor, digits, size, position);
    otp->filtering = FALSE;
  }
}
static void otp_round(cairo_t *cr, double x, double right, double height, double r) {
  cairo_new_sub_path(cr);
  cairo_arc(cr, right - r, 1 + r, r, -G_PI_2, 0);
  cairo_arc(cr, right - r, height - 1 - r, r, 0, G_PI_2);
  cairo_arc(cr, x + r, height - 1 - r, r, G_PI_2, G_PI);
  cairo_arc(cr, x + r, 1 + r, r, G_PI, G_PI + G_PI_2);
  cairo_close_path(cr);
}
static void otp_draw(GtkWidget *widget, GtkSnapshot *snapshot, const OtpCells *otp,
                     const char *digits, int length, gboolean focused, int start, int end) {
  double w = gtk_widget_get_width(widget), h = gtk_widget_get_height(widget);
  if (w <= 0 || h <= 0 || !otp->count) return;
  double cell = otp_cell(widget, otp), gap = otp_gap(widget, otp), radius = MIN(9., cell / 3);
  graphene_rect_t bounds = GRAPHENE_RECT_INIT(0, 0, w, h);
  cairo_t *cr = gtk_snapshot_append_cairo(snapshot, &bounds);
  cairo_set_line_width(cr, 1);
  GdkRGBA fg;
  gtk_style_context_get_color(gtk_widget_get_style_context(widget), &fg);
  GdkRGBA accent = fg.red > .5 ? (GdkRGBA){.51, .73, 1, 1}
                                : (GdkRGBA){.09, .41, .82, 1};
  PangoLayout *layout = gtk_widget_create_pango_layout(widget, NULL);
  PangoFontDescription *font = pango_font_description_new();
  pango_font_description_set_absolute_size(font, MIN(26., MIN(.82 * cell, .6 * h)) * PANGO_SCALE);
  pango_layout_set_font_description(layout, font);
  pango_font_description_free(font);
  double group = 0, left = 0;
  for (int i = 0; i < otp->count; ++i) {
    double right = left + cell;
    if (focused && (start == end ? i == MIN(start, otp->count - 1)
                                : i >= start && i < end)) {
      cairo_set_source_rgba(cr, accent.red, accent.green, accent.blue,
                            start == end ? .15 : .31);
      otp_round(cr, left + 1, right - 1, h, radius);
      cairo_fill(cr);
      if (start == end) {
        gdk_cairo_set_source_rgba(cr, &accent);
        cairo_rectangle(cr, left + cell * .24, h - 5, cell * .52, 2);
        cairo_fill(cr);
      }
    }
    if (i < length) {
      pango_layout_set_text(layout, digits ? digits + i : "•", digits ? 1 : -1);
      int width, height;
      pango_layout_get_pixel_size(layout, &width, &height);
      gdk_cairo_set_source_rgba(cr, &fg);
      cairo_move_to(cr, left + (cell - width) / 2, (h - height) / 2);
      pango_cairo_show_layout(cr, layout);
    }
    cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, .37 * fg.alpha);
    if (otp_end(otp, i)) {
      otp_round(cr, group + 1, right - 1, h, radius);
      group = left = right + gap;
    } else {
      cairo_move_to(cr, right, 1);
      cairo_line_to(cr, right, h - 1);
      left = right;
    }
    cairo_stroke(cr);
  }
  g_object_unref(layout);
  cairo_destroy(cr);
}
static void otp_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  gboolean focused = gtk_widget_get_state_flags(widget) & GTK_STATE_FLAG_FOCUS_WITHIN;
  int start, end;
  if (!gtk_editable_get_selection_bounds(GTK_EDITABLE(widget), &start, &end))
    start = end = gtk_editable_get_position(GTK_EDITABLE(widget));
  int length = gtk_entry_get_text_length(GTK_ENTRY(widget));
  const char *digits = gtk_entry_get_visibility(GTK_ENTRY(widget))
                           ? gtk_editable_get_text(GTK_EDITABLE(widget)) : NULL;
  otp_draw(widget, snapshot, &((EidosOtp *)widget)->cells, digits, length, focused, start, end);
}
static void eidos_otp_class_init(EidosOtpClass *cls) {
  GtkWidgetClass *widget = GTK_WIDGET_CLASS(cls);
  gtk_widget_class_set_css_name(widget, "eidos-otp");
  widget->snapshot = otp_snapshot;
}
static void eidos_otp_init(EidosOtp *otp) {
  GtkGesture *drag = gtk_gesture_drag_new();
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(drag), GTK_PHASE_CAPTURE);
  g_signal_connect(drag, "drag-begin", G_CALLBACK(otp_begin), otp);
  g_signal_connect(drag, "drag-update", G_CALLBACK(otp_drag), otp);
  gtk_widget_add_controller(GTK_WIDGET(otp), GTK_EVENT_CONTROLLER(drag));
  GtkEditable *delegate = gtk_editable_get_delegate(GTK_EDITABLE(otp));
  g_signal_connect_object(delegate, "insert-text", G_CALLBACK(otp_insert), otp, 0);
  g_signal_connect_swapped(otp, "notify::cursor-position", G_CALLBACK(gtk_widget_queue_draw), otp);
  g_signal_connect_swapped(otp, "notify::selection-bound", G_CALLBACK(gtk_widget_queue_draw), otp);
  g_signal_connect_swapped(otp, "changed", G_CALLBACK(gtk_widget_queue_draw), otp);
}
static void otp_cells_init(OtpCells *otp, guint32 ends) {
  if (!ends) g_error("Missing code groups");
  otp->ends = ends;
  otp->count = g_bit_nth_msf(ends, -1) + 1;
  otp->gaps = -1;
  for (int i = 0; i < otp->count; ++i) otp->gaps += otp_end(otp, i);
}
static GtkWidget *otp_new(guint32 ends, gboolean masked) {
  EidosOtp *otp = g_object_new(eidos_otp_get_type(), NULL);
  otp_cells_init(&otp->cells, ends);
  gtk_entry_set_visibility(GTK_ENTRY(otp), !masked);
  gtk_entry_set_input_purpose(GTK_ENTRY(otp), masked ? GTK_INPUT_PURPOSE_PIN : GTK_INPUT_PURPOSE_DIGITS);
  gtk_entry_set_max_length(GTK_ENTRY(otp), otp->cells.count);
  gtk_editable_set_width_chars(GTK_EDITABLE(otp), 1);
  return GTK_WIDGET(otp);
}

typedef struct {
  GtkWidget parent;
  OtpCells cells;
  char digits[33];
} EidosOtpDisplay;
typedef GtkWidgetClass EidosOtpDisplayClass;
G_DEFINE_TYPE(EidosOtpDisplay, eidos_otp_display, GTK_TYPE_WIDGET)

static void otp_display_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  EidosOtpDisplay *display = (EidosOtpDisplay *)widget;
  otp_draw(widget, snapshot, &display->cells, display->digits,
           strlen(display->digits), FALSE, 0, 0);
}
static void eidos_otp_display_class_init(EidosOtpDisplayClass *cls) {
  gtk_widget_class_set_css_name(cls, "eidos-otp");
  gtk_widget_class_set_accessible_role(cls, GTK_ACCESSIBLE_ROLE_LABEL);
  cls->snapshot = otp_display_snapshot;
}
static void eidos_otp_display_init(EidosOtpDisplay *display) {
  gtk_widget_set_can_target(GTK_WIDGET(display), FALSE);
  gtk_widget_set_focusable(GTK_WIDGET(display), FALSE);
}
static void otp_display_update(GtkWidget *widget, const char *value) {
  EidosOtpDisplay *display = (EidosOtpDisplay *)widget;
  g_strlcpy(display->digits, value, display->cells.count + 1);
  GString *spoken = g_string_new(g_object_get_data(G_OBJECT(widget), "otp-label"));
  for (int i = 0; display->digits[i]; ++i) {
    if (i == 0 || otp_end(&display->cells, i - 1)) g_string_append_c(spoken, ' ');
    g_string_append_c(spoken, display->digits[i]);
  }
  gtk_accessible_update_property(GTK_ACCESSIBLE(widget),
                                 GTK_ACCESSIBLE_PROPERTY_LABEL, spoken->str, -1);
  g_string_free(spoken, TRUE);
  gtk_widget_queue_draw(widget);
}
static GtkWidget *otp_display_new(guint32 ends, const char *label, const char *value) {
  EidosOtpDisplay *display = g_object_new(eidos_otp_display_get_type(), NULL);
  otp_cells_init(&display->cells, ends);
  g_object_set_data_full(G_OBJECT(display), "otp-label", g_strdup(label), g_free);
  otp_display_update(GTK_WIDGET(display), value);
  return GTK_WIDGET(display);
}
