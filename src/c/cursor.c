// cursor — a console-inspired Pebble Time 2 watchface.
//
// Layout: big monospace time, small monospace date below. The trailing
// "_" cursor appears only during transition animations — at rest each
// line is just its text.
//
//   rest:  22:54           animating:  22:54_  → 22:5_ → ... → _ → ...
//          wed  3 jun                          → 22:5_ → 22:55_ → 22:55
//
// A red status line at the bottom appears only when something needs
// attention: "bat N%" when the battery is below 10%, "no bt" when the
// watch has lost its phone, both side by side when both are true, and
// nothing otherwise. The same erase-and-retype animation drives the
// time, date and status layers.
//
// Settings (via the Pebble phone app's configuration page, Clay-driven):
//   - DIGIT_COLOR     : the color of the time + date glyphs
//   - TIME_FORMAT_12H : when true, display "%I:%M" instead of "%H:%M"
// Both persist across watch restarts.

#include <pebble.h>

// The auto-generated message_keys.auto.c defines these as uint32_t at
// build time from package.json's messageKeys array. The companion
// auto.h is generated empty in current SDK; declare them ourselves.
extern uint32_t MESSAGE_KEY_DIGIT_COLOR;
extern uint32_t MESSAGE_KEY_TIME_FORMAT_12H;

#define ANIM_FRAME_MS 180
#define LOW_BATTERY_THRESHOLD 10

#define PERSIST_KEY_DIGIT_COLOR 1
#define PERSIST_KEY_TIME_FORMAT_12H 2

// Default digit color when no setting has been saved yet — phosphor green.
#define DEFAULT_DIGIT_COLOR_RGB 0x00FF00

// ─── TextAnimator ────────────────────────────────────────────────────
//
// A small state machine that animates a TextLayer's text by walking a
// trailing "_" cursor left to erase the current value, then typing the
// new value char-by-char with the cursor pushed past each landed glyph.
//
//   erase phase:  "AAA_" → "AA_" → "A_" → "_"
//   type phase:   "_" → "B_" → "BB_" → "BBB_" → "BBB" (cursor stripped)
//
// Targets that equal the current display short-circuit (no animation).
// Empty current → non-empty target: starts from "_" and types in.
// Non-empty current → empty target: erases all the way to "_" and ends
// with the cursor stripped (empty visible).

typedef enum {
  ANIM_IDLE,
  ANIM_ERASING,
  ANIM_TYPING,
} AnimPhase;

typedef struct {
  TextLayer *layer;       // The layer this animator drives.
  char *display_buf;      // Buffer the layer reads from; we mutate it.
  size_t buf_size;        // Capacity of display_buf, including NUL.
  char target[16];        // What we're animating toward; can be "".
  AnimPhase phase;
  int step;
  AppTimer *timer;
} TextAnimator;

static void text_animator_tick(void *data);

static void text_animator_init(TextAnimator *a, TextLayer *layer,
                               char *buf, size_t buf_size) {
  a->layer = layer;
  a->display_buf = buf;
  a->buf_size = buf_size;
  a->phase = ANIM_IDLE;
  a->step = 0;
  a->timer = NULL;
  a->target[0] = '\0';
  buf[0] = '\0';
}

// Skip the animation entirely — used at launch so the face shows the
// right state the instant window_load completes.
static void text_animator_set_immediate(TextAnimator *a, const char *value) {
  if (a->timer) {
    app_timer_cancel(a->timer);
    a->timer = NULL;
  }
  strncpy(a->display_buf, value, a->buf_size - 1);
  a->display_buf[a->buf_size - 1] = '\0';
  text_layer_set_text(a->layer, a->display_buf);
  a->phase = ANIM_IDLE;
}

// Begin an erase-then-retype sequence toward `target`. If a prior
// animation is in flight, cancel it; the new sequence starts from
// whatever is currently displayed.
static void text_animator_start(TextAnimator *a, const char *target) {
  if (strcmp(a->display_buf, target) == 0) return;

  if (a->timer) {
    app_timer_cancel(a->timer);
    a->timer = NULL;
  }

  strncpy(a->target, target, sizeof(a->target) - 1);
  a->target[sizeof(a->target) - 1] = '\0';

  int len = (int)strlen(a->display_buf);
  if (len == 0 && a->buf_size >= 2) {
    // Coming from empty — wake the cursor up alone so the typing phase
    // has something to push past.
    a->display_buf[0] = '_';
    a->display_buf[1] = '\0';
    text_layer_set_text(a->layer, a->display_buf);
  } else if (len > 0 && a->display_buf[len - 1] != '_'
             && len < (int)a->buf_size - 1) {
    // Append the cursor to the current text so erase begins with the
    // user seeing "_" wake up at the end of the line.
    a->display_buf[len] = '_';
    a->display_buf[len + 1] = '\0';
    text_layer_set_text(a->layer, a->display_buf);
  }

  a->phase = ANIM_ERASING;
  a->step = 0;
  a->timer = app_timer_register(ANIM_FRAME_MS, text_animator_tick, a);
}

static void text_animator_tick(void *data) {
  TextAnimator *a = (TextAnimator *)data;
  a->timer = NULL;
  int len = (int)strlen(a->display_buf);

  if (a->phase == ANIM_ERASING) {
    if (len > 1) {
      // "...X_" → "..._"
      a->display_buf[len - 2] = '_';
      a->display_buf[len - 1] = '\0';
      text_layer_set_text(a->layer, a->display_buf);
      a->timer = app_timer_register(ANIM_FRAME_MS, text_animator_tick, a);
    } else {
      // Buffer is just "_" — flip to typing.
      a->phase = ANIM_TYPING;
      a->step = 0;
      a->timer = app_timer_register(ANIM_FRAME_MS, text_animator_tick, a);
    }
    return;
  }

  if (a->phase == ANIM_TYPING) {
    int target_len = (int)strlen(a->target);
    if (a->step < target_len) {
      a->display_buf[a->step] = a->target[a->step];
      a->display_buf[a->step + 1] = '_';
      a->display_buf[a->step + 2] = '\0';
      a->step++;
      text_layer_set_text(a->layer, a->display_buf);
      a->timer = app_timer_register(ANIM_FRAME_MS, text_animator_tick, a);
    } else {
      // Strip the trailing cursor so rest state is bare text.
      if (len > 0 && a->display_buf[len - 1] == '_') {
        a->display_buf[len - 1] = '\0';
        text_layer_set_text(a->layer, a->display_buf);
      }
      a->phase = ANIM_IDLE;
    }
  }
}

static void text_animator_cancel(TextAnimator *a) {
  if (a->timer) {
    app_timer_cancel(a->timer);
    a->timer = NULL;
  }
  a->phase = ANIM_IDLE;
}

// ─── Watchface state ─────────────────────────────────────────────────

static Window *s_window;
static TextLayer *s_time_layer;
static TextLayer *s_date_layer;
static TextLayer *s_status_layer;
static GFont s_time_font;
static GFont s_date_font;

// "HH:MM_" + NUL = 7; +1 slack. Live buffers the animators mutate.
static char s_time_buf[8];
// "thu  3 jun_" + NUL = 12; +4 slack.
static char s_date_buf[16];
// "bat 9%  no bt_" + NUL = 15; +1 slack.
static char s_status_buf[16];

static TextAnimator s_time_anim;
static TextAnimator s_date_anim;
static TextAnimator s_status_anim;

// What the status line shows, kept so either event can redraw both parts.
static BatteryChargeState s_battery;
static bool s_bt_connected = true;

// Persisted settings — loaded at init, mutated by the inbox handler.
static int s_digit_color_rgb;
static bool s_time_format_12h;

// ─── Formatters ──────────────────────────────────────────────────────

static const char *time_format(void) {
  return s_time_format_12h ? "%I:%M" : "%H:%M";
}

static void format_time_string(char *buf, size_t size, struct tm *t) {
  strftime(buf, size, time_format(), t);
  // 12-hour clocks read "9:41", not "09:41".
  if (s_time_format_12h && buf[0] == '0') memmove(buf, buf + 1, strlen(buf));
}

static void format_date_string(char *buf, size_t size, struct tm *t) {
  strftime(buf, size, "%a %e %b", t);
  for (char *p = buf; *p; ++p) {
    if (*p >= 'A' && *p <= 'Z') *p += 32;
  }
}

static void format_status_string(char *buf, size_t size) {
  bool low = s_battery.charge_percent < LOW_BATTERY_THRESHOLD;
  if (low && !s_bt_connected) {
    snprintf(buf, size, "bat %d%%  no bt", s_battery.charge_percent);
  } else if (low) {
    snprintf(buf, size, "bat %d%%", s_battery.charge_percent);
  } else if (!s_bt_connected) {
    snprintf(buf, size, "no bt");
  } else {
    buf[0] = '\0';
  }
}

static void update_status(void) {
  char buf[16];
  format_status_string(buf, sizeof(buf));
  text_animator_start(&s_status_anim, buf);
}

// ─── Event handlers ──────────────────────────────────────────────────

static void tick_handler(struct tm *t, TimeUnits units_changed) {
  char buf[16];
  format_time_string(buf, sizeof(buf), t);
  text_animator_start(&s_time_anim, buf);

  if (units_changed & DAY_UNIT) {
    format_date_string(buf, sizeof(buf), t);
    text_animator_start(&s_date_anim, buf);
  }
}

static void battery_handler(BatteryChargeState state) {
  s_battery = state;
  update_status();
}

static void bt_handler(bool connected) {
  s_bt_connected = connected;
  update_status();
}

// ─── Settings ────────────────────────────────────────────────────────

static void apply_digit_color(void) {
  GColor c = GColorFromHEX(s_digit_color_rgb);
  if (s_time_layer) text_layer_set_text_color(s_time_layer, c);
  if (s_date_layer) text_layer_set_text_color(s_date_layer, c);
  // The status line stays red on purpose — it's a warning, not a styled element.
}

static void inbox_received(DictionaryIterator *iter, void *context) {
  bool needs_time_redraw = false;

  Tuple *color_tuple = dict_find(iter, MESSAGE_KEY_DIGIT_COLOR);
  if (color_tuple) {
    s_digit_color_rgb = (int)color_tuple->value->int32;
    persist_write_int(PERSIST_KEY_DIGIT_COLOR, s_digit_color_rgb);
    apply_digit_color();
  }

  Tuple *format_tuple = dict_find(iter, MESSAGE_KEY_TIME_FORMAT_12H);
  if (format_tuple) {
    bool new_format = (format_tuple->value->int32 != 0);
    if (new_format != s_time_format_12h) {
      s_time_format_12h = new_format;
      persist_write_bool(PERSIST_KEY_TIME_FORMAT_12H, s_time_format_12h);
      needs_time_redraw = true;
    }
  }

  if (needs_time_redraw) {
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    char buf[16];
    format_time_string(buf, sizeof(buf), tm);
    // Settings change is a "now" event; snap rather than animate so
    // the user sees the new format immediately on save.
    text_animator_set_immediate(&s_time_anim, buf);
  }
}

static void load_settings(void) {
  if (persist_exists(PERSIST_KEY_DIGIT_COLOR)) {
    s_digit_color_rgb = persist_read_int(PERSIST_KEY_DIGIT_COLOR);
  } else {
    s_digit_color_rgb = DEFAULT_DIGIT_COLOR_RGB;
  }
  if (persist_exists(PERSIST_KEY_TIME_FORMAT_12H)) {
    s_time_format_12h = persist_read_bool(PERSIST_KEY_TIME_FORMAT_12H);
  } else {
    s_time_format_12h = false;
  }
}

// ─── Window lifecycle ────────────────────────────────────────────────

static void window_load(Window *win) {
  Layer *root = window_get_root_layer(win);
  GRect bounds = layer_get_bounds(root);

  s_time_font = fonts_load_custom_font(
      resource_get_handle(RESOURCE_ID_FONT_MONO_BOLD_54));
  s_date_font = fonts_load_custom_font(
      resource_get_handle(RESOURCE_ID_FONT_MONO_LIGHT_24));

  GColor digit_color = GColorFromHEX(s_digit_color_rgb);

  s_time_layer = text_layer_create(
      GRect(0, bounds.size.h / 2 - 54, bounds.size.w, 72));
  text_layer_set_background_color(s_time_layer, GColorClear);
  text_layer_set_text_color(s_time_layer, digit_color);
  text_layer_set_font(s_time_layer, s_time_font);
  text_layer_set_text_alignment(s_time_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(s_time_layer));

  s_date_layer = text_layer_create(
      GRect(0, bounds.size.h / 2 + 30, bounds.size.w, 32));
  text_layer_set_background_color(s_date_layer, GColorClear);
  text_layer_set_text_color(s_date_layer, digit_color);
  text_layer_set_font(s_date_layer, s_date_font);
  text_layer_set_text_alignment(s_date_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(s_date_layer));

  s_status_layer = text_layer_create(
      GRect(0, bounds.size.h - 30, bounds.size.w, 26));
  text_layer_set_background_color(s_status_layer, GColorClear);
  text_layer_set_text_color(s_status_layer, GColorRed);
  text_layer_set_font(s_status_layer, s_date_font);
  text_layer_set_text_alignment(s_status_layer, GTextAlignmentCenter);
  layer_add_child(root, text_layer_get_layer(s_status_layer));

  text_animator_init(&s_time_anim, s_time_layer,
                     s_time_buf, sizeof(s_time_buf));
  text_animator_init(&s_date_anim, s_date_layer,
                     s_date_buf, sizeof(s_date_buf));
  text_animator_init(&s_status_anim, s_status_layer,
                     s_status_buf, sizeof(s_status_buf));

  time_t now = time(NULL);
  struct tm *t = localtime(&now);
  char buf[16];
  format_time_string(buf, sizeof(buf), t);
  text_animator_set_immediate(&s_time_anim, buf);
  format_date_string(buf, sizeof(buf), t);
  text_animator_set_immediate(&s_date_anim, buf);
  s_battery = battery_state_service_peek();
  s_bt_connected = connection_service_peek_pebble_app_connection();
  format_status_string(buf, sizeof(buf));
  text_animator_set_immediate(&s_status_anim, buf);
}

static void window_unload(Window *win) {
  text_animator_cancel(&s_time_anim);
  text_animator_cancel(&s_date_anim);
  text_animator_cancel(&s_status_anim);
  text_layer_destroy(s_time_layer);
  text_layer_destroy(s_date_layer);
  text_layer_destroy(s_status_layer);
  fonts_unload_custom_font(s_time_font);
  fonts_unload_custom_font(s_date_font);
  s_time_layer = NULL;
  s_date_layer = NULL;
  s_status_layer = NULL;
}

// ─── Boot / shutdown ─────────────────────────────────────────────────

static void init(void) {
  load_settings();

  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_window_handlers(s_window, (WindowHandlers){
      .load = window_load,
      .unload = window_unload,
  });
  window_stack_push(s_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT | DAY_UNIT, tick_handler);
  battery_state_service_subscribe(battery_handler);
  connection_service_subscribe((ConnectionHandlers){
      .pebble_app_connection_handler = bt_handler,
  });

  app_message_register_inbox_received(inbox_received);
  app_message_open(64, 64);
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
  connection_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
