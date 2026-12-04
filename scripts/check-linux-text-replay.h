/* Always-update reference for retained text across transforms and paint
 * targets. */
static void reference_text(const NativeDrawing *drawing, cairo_t *cr) {
  cairo_save(cr);
  cairo_rectangle(cr, 0, 0, 800, 600);
  cairo_clip(cr);
  for (size_t i = 0; i < drawing->len; i++) {
    const EidosDrawCommand *command = &drawing->commands[i];
    const float *a = command->args;
    switch (command->op) {
    case EIDOS_DRAW_SAVE:
      cairo_save(cr);
      break;
    case EIDOS_DRAW_RESTORE:
      cairo_restore(cr);
      break;
    case EIDOS_DRAW_TRANSFORM: {
      cairo_matrix_t matrix = {a[0], a[1], a[2], a[3], a[4], a[5]};
      cairo_transform(cr, &matrix);
      break;
    }
    case EIDOS_DRAW_TEXT:
      drawing_color(cr, command->color);
      pango_cairo_update_layout(cr, drawing->layouts[i]);
      cairo_move_to(cr, a[0], a[1]);
      pango_cairo_show_layout(cr, drawing->layouts[i]);
      break;
    default:
      g_assert_not_reached();
    }
  }
  cairo_restore(cr);
}
static void verify_text_replay(void) {
  EidosBytes text = {(const uint8_t *)"Transform text", 14};
  EidosBytes other = {(const uint8_t *)"Other text", 10};
  EidosDrawCommand commands[] = {
      {.op = EIDOS_DRAW_TEXT,
       .args = {10, 10, 14},
       .text = text,
       .color = 0xffffffff},
      {.op = EIDOS_DRAW_TEXT,
       .args = {20, 30, 14},
       .text = text,
       .color = 0xff0000ff},
      {.op = EIDOS_DRAW_SAVE},
      {.op = EIDOS_DRAW_TRANSFORM, .args = {1.2, .3, -.2, .9, 50, 10}},
      {.op = EIDOS_DRAW_TEXT,
       .args = {10, 10, 14},
       .text = text,
       .color = 0xffffffff},
      {.op = EIDOS_DRAW_TEXT,
       .args = {10, 40, 22},
       .text = other,
       .color = 0xffffffff},
      {.op = EIDOS_DRAW_TEXT,
       .args = {10, 70, 14},
       .text = text,
       .color = 0xffffffff},
      {.op = EIDOS_DRAW_RESTORE},
      {.op = EIDOS_DRAW_TEXT,
       .args = {10, 100, 14},
       .text = text,
       .color = 0xffffffff},
      {.op = EIDOS_DRAW_TEXT,
       .args = {10, 120, 14},
       .text = text,
       .color = 0xffffffff}};
  EidosDrawing source = {800, 600, commands, G_N_ELEMENTS(commands)};
  NativeDrawing drawing = {0}, reference = {0};
  drawing_set(&drawing, &source);
  drawing_set(&reference, &source);
  for (int phase = 0; phase < 3; phase++) {
    cairo_surface_t *a =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
    cairo_surface_t *b =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
    cairo_t *ca = cairo_create(a), *cb = cairo_create(b);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(
        options, phase == 1 ? CAIRO_ANTIALIAS_NONE : CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(
        options, phase == 2 ? CAIRO_HINT_STYLE_FULL : CAIRO_HINT_STYLE_NONE);
    cairo_set_font_options(ca, options);
    cairo_set_font_options(cb, options);
    cairo_scale(ca, 1 + phase * .15, 1 + phase * .15);
    cairo_scale(cb, 1 + phase * .15, 1 + phase * .15);
    reference_text(&reference, ca);
    drawing_paint(&drawing, cb, 800, 600);
    cairo_surface_flush(a);
    cairo_surface_flush(b);
    g_assert_cmpmem(cairo_image_surface_get_data(a),
                    cairo_image_surface_get_stride(a) * 600,
                    cairo_image_surface_get_data(b),
                    cairo_image_surface_get_stride(b) * 600);
    cairo_font_options_destroy(options);
    cairo_destroy(ca);
    cairo_destroy(cb);
    cairo_surface_destroy(a);
    cairo_surface_destroy(b);
  }
  drawing_clear(&drawing);
  drawing_clear(&reference);
}
