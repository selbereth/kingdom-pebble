// Kingdom - a menu-driven colony sim for Pebble. Each turn is a season: allocate workers, set taxes,
// build, research, deal with neighbours, then end the season and face the event cards.
// Rules live in kingdom.c (host-testable); this file is the UI.
#include <pebble.h>
#include "kingdom.h"

#define KEY_GAME 1
#define KEY_BEST 2
#define T_LEN 28
#define S_LEN 44

static K g;
static char s_msg[560];

#define GFONT(k) fonts_get_system_font(k)
#define COL_HDR PBL_IF_COLOR_ELSE(GColorDarkGreen, GColorBlack)
#define COL_HL PBL_IF_COLOR_ELSE(GColorImperialPurple, GColorBlack)

// Row text wraps instead of being cut off, so the layout is measured per screen width.
#define WIDE (PBL_DISPLAY_WIDTH >= 200)
#define HDR_SEP (WIDE ? "  " : "\n")        // headers that don't fit one line on narrow screens break here
#define ROW_PAD (WIDE ? 10 : 5)
#define ROW_MIN_H (WIDE ? 60 : 44)
#define ROW_GAP (WIDE ? 8 : 2)
#define ROW_TFONT GFONT(WIDE ? FONT_KEY_GOTHIC_28_BOLD : FONT_KEY_GOTHIC_24_BOLD)
#define ROW_SFONT GFONT(WIDE ? FONT_KEY_GOTHIC_24 : FONT_KEY_GOTHIC_18)

static void deferred_destroy(void *w) { window_destroy((Window *)w); }

// ---------------------------------------------------------------- persistence
static void save_game(void) { persist_write_data(KEY_GAME, &g, sizeof(g)); }
static void new_game(void) { k_new(&g, (uint32_t)time(NULL)); }
static void load_game(void) {
  if (persist_exists(KEY_GAME) && persist_get_size(KEY_GAME) == (int)sizeof(g)) {
    persist_read_data(KEY_GAME, &g, sizeof(g));
    if (g.ver == SAVE_VER && !g.done) return;
  }
  new_game();
}

// ---------------------------------------------------------------- message window (scrollable text)
static ScrollLayer *s_ms;
static TextLayer *s_mt;
static void (*s_after)(void);       // runs once after the message is dismissed

static void run_after(void *c) {
  void (*f)(void) = s_after;
  s_after = NULL;
  if (f) f();
}
static void msg_dismiss(ClickRecognizerRef r, void *c) {
  window_stack_pop(true);
  if (s_after) app_timer_register(0, run_after, NULL);
}
static void msg_cc(void *ctx) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 100, scroll_layer_scroll_up_click_handler);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 100, scroll_layer_scroll_down_click_handler);
  window_set_click_context(BUTTON_ID_UP, ctx);
  window_set_click_context(BUTTON_ID_DOWN, ctx);
  window_single_click_subscribe(BUTTON_ID_SELECT, msg_dismiss);
}
static void msg_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  s_ms = scroll_layer_create(b);
  s_mt = text_layer_create(GRect(4, 2, b.size.w - 8, 2000));
  text_layer_set_font(s_mt, GFONT(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_color(s_mt, GColorWhite);
  text_layer_set_background_color(s_mt, GColorClear);
  text_layer_set_text(s_mt, s_msg);
  GSize sz = text_layer_get_content_size(s_mt);
  text_layer_set_size(s_mt, GSize(b.size.w - 8, sz.h + 6));
  scroll_layer_set_content_size(s_ms, GSize(b.size.w, sz.h + 12));
  scroll_layer_add_child(s_ms, text_layer_get_layer(s_mt));
  layer_add_child(root, scroll_layer_get_layer(s_ms));
  window_set_click_config_provider_with_context(w, msg_cc, s_ms);
}
static void msg_unload(Window *w) {
  text_layer_destroy(s_mt);
  scroll_layer_destroy(s_ms);
  app_timer_register(0, deferred_destroy, w);
}
static void show_text(const char *t) {   // t may be k_msg / k_report: copy first
  if (t != s_msg) snprintf(s_msg, sizeof(s_msg), "%s", t);
  Window *w = window_create();
  window_set_background_color(w, GColorBlack);
  window_set_window_handlers(w, (WindowHandlers){.load = msg_load, .unload = msg_unload});
  window_stack_push(w, true);
}
#define SHOWF(...) do { snprintf(s_msg, sizeof(s_msg), __VA_ARGS__); show_text(s_msg); } while (0)

// Pebble app stacks are tiny (about 2 KB) and row/header callbacks run deep inside window pushes,
// so their larger temporaries live here instead of on the stack.
static Econ s_econ;
static EvText s_ev;
static char s_rt[T_LEN], s_rs[S_LEN], s_hdr[64];

// ---------------------------------------------------------------- generic menu screen
typedef struct Screen {
  void (*header)(char *b, size_t n);
  int (*count)(void);
  void (*row)(int i, char *t, char *s);       // fill title (T_LEN) / subtitle (S_LEN)
  bool (*select)(int i);                      // true => reload menu
} Screen;

typedef struct {
  const Screen *sc;
  MenuLayer *menu;
  Layer *header;       // fixed above the menu, so it stays visible while scrolling
} SCtx;

static int text_h(const char *t, GFont f, int w) {
  return graphics_text_layout_get_content_size(t, f, GRect(0, 0, w, 500), GTextOverflowModeWordWrap, GTextAlignmentLeft).h;
}

static uint16_t sc_rows(MenuLayer *m, uint16_t sec, void *d) { return ((SCtx *)d)->sc->count(); }
static void sc_hdraw(Layer *l, GContext *ctx) {
  SCtx *c = *(SCtx **)layer_get_data(l);
  s_hdr[0] = 0;
  c->sc->header(s_hdr, sizeof(s_hdr));
  GRect r = layer_get_bounds(l);
  graphics_context_set_fill_color(ctx, COL_HDR);
  graphics_fill_rect(ctx, r, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, s_hdr, GFONT(FONT_KEY_GOTHIC_14_BOLD), GRect(3, -2, r.size.w - 6, r.size.h + 2),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
}
// Heights of a row's title and subtitle once wrapped to width w.
static void row_measure(SCtx *c, int row, int w, int *th, int *sh) {
  s_rt[0] = s_rs[0] = 0;
  c->sc->row(row, s_rt, s_rs);
  *th = text_h(s_rt, ROW_TFONT, w);
  *sh = s_rs[0] ? text_h(s_rs, ROW_SFONT, w) : 0;
}
static int16_t sc_rowh(MenuLayer *m, MenuIndex *idx, void *d) {
  int th, sh;
  row_measure(d, idx->row, layer_get_bounds(menu_layer_get_layer(m)).size.w - 2 * ROW_PAD, &th, &sh);
  int h = th + sh + ROW_GAP;
  return h > ROW_MIN_H ? h : ROW_MIN_H;
}
static void sc_rowdraw(GContext *ctx, const Layer *cell, MenuIndex *idx, void *d) {
  int th, sh;
  GRect b = layer_get_bounds(cell);
  int w = b.size.w - 2 * ROW_PAD;
  row_measure(d, idx->row, w, &th, &sh);
  int y = (b.size.h - th - sh) / 2 - 3;
  graphics_draw_text(ctx, s_rt, ROW_TFONT, GRect(ROW_PAD, y, w, th + 4), GTextOverflowModeWordWrap, GTextAlignmentLeft, NULL);
  if (s_rs[0])
    graphics_draw_text(ctx, s_rs, ROW_SFONT, GRect(ROW_PAD, y + th, w, sh + 4), GTextOverflowModeWordWrap, GTextAlignmentLeft, NULL);
}
static void sc_select(MenuLayer *m, MenuIndex *idx, void *d) {
  SCtx *c = d;
  if (c->sc->select(idx->row)) {
    menu_layer_reload_data(c->menu);
    layer_mark_dirty(c->header);
    MenuIndex cur = menu_layer_get_selected_index(c->menu);
    int n = c->sc->count();
    if ((int)cur.row >= n) menu_layer_set_selected_index(c->menu, (MenuIndex){0, (uint16_t)(n > 0 ? n - 1 : 0)}, MenuRowAlignCenter, false);
  }
}
static void sc_load(Window *w) {
  SCtx *c = window_get_user_data(w);
  Layer *root = window_get_root_layer(w);
  GRect b = layer_get_bounds(root);
  s_hdr[0] = 0;
  c->sc->header(s_hdr, sizeof(s_hdr));
  int hh = text_h(s_hdr, GFONT(FONT_KEY_GOTHIC_14_BOLD), b.size.w - 6) + 2;
  c->header = layer_create_with_data(GRect(0, 0, b.size.w, hh), sizeof(SCtx *));
  *(SCtx **)layer_get_data(c->header) = c;
  layer_set_update_proc(c->header, sc_hdraw);
  c->menu = menu_layer_create(GRect(0, hh, b.size.w, b.size.h - hh));
  menu_layer_set_callbacks(c->menu, c, (MenuLayerCallbacks){
    .get_num_rows = sc_rows, .get_cell_height = sc_rowh, .draw_row = sc_rowdraw, .select_click = sc_select});
#ifdef PBL_COLOR
  menu_layer_set_normal_colors(c->menu, GColorBlack, GColorWhite);
  menu_layer_set_highlight_colors(c->menu, COL_HL, GColorWhite);
#endif
  menu_layer_set_click_config_onto_window(c->menu, w);
  layer_add_child(root, menu_layer_get_layer(c->menu));
  layer_add_child(root, c->header);
}
static void sc_appear(Window *w) {
  SCtx *c = window_get_user_data(w);
  if (c->menu) {
    menu_layer_reload_data(c->menu);
    layer_mark_dirty(c->header);
  }
  save_game();
}
static void sc_unload(Window *w) {
  SCtx *c = window_get_user_data(w);
  menu_layer_destroy(c->menu);
  layer_destroy(c->header);
  free(c);
  app_timer_register(0, deferred_destroy, w);
}
static void push_screen(const Screen *sc) {
  SCtx *c = malloc(sizeof(SCtx));
  if (!c) return;
  c->sc = sc;
  c->menu = NULL;
  Window *w = window_create();
  window_set_user_data(w, c);
  window_set_background_color(w, GColorBlack);
  window_set_window_handlers(w, (WindowHandlers){.load = sc_load, .appear = sc_appear, .unload = sc_unload});
  window_stack_push(w, true);
}

// ---------------------------------------------------------------- game over
static void game_over(void) {
  int score = k_score(&g);
  int best = persist_exists(KEY_BEST) ? persist_read_int(KEY_BEST) : 0;
  bool record = score > best;
  if (record) persist_write_int(KEY_BEST, score);
  char t[160];
  k_end_text(&g, t, sizeof(t));
  snprintf(s_msg, sizeof(s_msg), "%s\n\nScore %d\nRank: %s\n%s\nYear %d, pop %d.\nA new reign begins.", t, score, k_rank(score),
           record ? "NEW BEST!" : "", g.turn / 4 + 1, g.pop);
  new_game();
  save_game();
  show_text(s_msg);
}

// ---------------------------------------------------------------- event cards
static const Screen EV_SC;
static void ev_header(char *b, size_t n) {
  k_event_text(&g, &s_ev);
  snprintf(b, n, "EVENT:%s%s", WIDE ? " " : "\n", s_ev.title);
}
static int ev_count(void) { return 3; }
static void ev_row(int i, char *t, char *s) {
  k_event_text(&g, &s_ev);
  if (i == 0) { snprintf(t, T_LEN, "Read the news"); snprintf(s, S_LEN, "%s", s_ev.title); }
  else if (i == 1) { snprintf(t, T_LEN, "%s", s_ev.a); snprintf(s, S_LEN, "%s", s_ev.as); }
  else { snprintf(t, T_LEN, "%s", s_ev.b); snprintf(s, S_LEN, "%s", s_ev.bs); }
}
static bool ev_select(int i) {
  if (i == 0) {
    k_event_text(&g, &s_ev);
    SHOWF("%s\n\n%s", s_ev.title, s_ev.desc);
    return false;
  }
  if (!k_event(&g, i - 1)) { show_text(k_msg); return false; }
  window_stack_pop(true);
  save_game();
  if (g.done) game_over();
  else show_text(k_msg);
  return false;
}
static const Screen EV_SC = {ev_header, ev_count, ev_row, ev_select};

static void after_report(void) {
  if (g.ev && !g.done) push_screen(&EV_SC);
}

static void end_season(void) {
  if (g.ev) { push_screen(&EV_SC); return; }
  if (!k_advance(&g)) return;
  save_game();
  if (g.done) { game_over(); return; }
  s_after = after_report;
  show_text(k_report);
}

// ---------------------------------------------------------------- allocate workers
static const int STEPS[3] = {1, 5, 10};
static int s_job, s_step;
static Layer *s_adj;

static void adj_draw(Layer *l, GContext *ctx) {
  GRect b = layer_get_bounds(l);
  int w = b.size.w, cw = w - 42, h = b.size.h;
  char buf[48];
  Econ e;
  k_econ(&g, &e);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  graphics_context_set_fill_color(ctx, COL_HDR);
  graphics_fill_rect(ctx, GRect(0, 0, w, 18), 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  snprintf(buf, sizeof(buf), "Idle %d  Pop %d", k_idle(&g), g.pop);
  graphics_draw_text(ctx, buf, GFONT(FONT_KEY_GOTHIC_14_BOLD), GRect(3, -2, w - 6, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, JOB_NAME[s_job], GFONT(FONT_KEY_GOTHIC_24_BOLD), GRect(4, 20, cw, 28),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorYellow, GColorWhite));
  snprintf(buf, sizeof(buf), "%d", g.job[s_job]);
  graphics_draw_text(ctx, buf, GFONT(FONT_KEY_GOTHIC_28_BOLD), GRect(4, 46, cw, 34),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_context_set_text_color(ctx, GColorWhite);
  char l1[32] = "", l2[32] = "", l3[32] = "";
  switch (s_job) {
    case J_FARM:
      snprintf(l1, sizeof(l1), "Food +%d (%s)", e.food, SEASON_NAME[g.turn & 3]);
      snprintf(l2, sizeof(l2), "Eaten -%d  Net %+d", e.eat, e.food - e.eat);
      snprintf(l3, sizeof(l3), "Stock %d/%d", g.stock[R_FOOD], k_cap(&g));
      break;
    case J_WOOD: snprintf(l1, sizeof(l1), "Wood +%d", e.wood); snprintf(l2, sizeof(l2), "Stock %d/%d", g.stock[R_WOOD], k_cap(&g)); break;
    case J_MINE:
      snprintf(l1, sizeof(l1), "Ore +%d", e.ore);
      snprintf(l2, sizeof(l2), "Stock %d/%d", g.stock[R_ORE], k_cap(&g));
      if (g.bld[B_SMITHY]) snprintf(l3, sizeof(l3), "Smithies: arms +%d", e.arms);
      break;
    case J_GUARD:
      snprintf(l1, sizeof(l1), "Power %d", k_power(&g));
      snprintf(l2, sizeof(l2), "Defense %d", k_defense(&g));
      snprintf(l3, sizeof(l3), "Upkeep %dg  Arms %d", e.upkeep, g.stock[R_ARMS]);
      break;
    default:
      snprintf(l1, sizeof(l1), "Knowledge +%d", e.know);
      if (g.res_cur != 255) snprintf(l2, sizeof(l2), "%s %d/%d", TECH[g.res_cur].name, g.prog[g.res_cur], TECH[g.res_cur].cost);
      else snprintf(l2, sizeof(l2), "Pick a study!");
  }
  GFont f = GFONT(FONT_KEY_GOTHIC_18);
  graphics_draw_text(ctx, l1, f, GRect(4, 84, w - 6, 22), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, l2, f, GRect(4, 104, w - 6, 22), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, l3, f, GRect(4, 124, w - 6, 22), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorCyan, GColorWhite));
  f = GFONT(FONT_KEY_GOTHIC_18_BOLD);
  graphics_draw_text(ctx, "ADD", f, GRect(w - 40, 24, 38, 22), GTextOverflowModeFill, GTextAlignmentRight, NULL);
  snprintf(buf, sizeof(buf), "x%d", STEPS[s_step]);
  graphics_draw_text(ctx, buf, f, GRect(w - 40, 46, 38, 22), GTextOverflowModeFill, GTextAlignmentRight, NULL);
  graphics_draw_text(ctx, "TAKE", f, GRect(w - 40, h - (WIDE ? 48 : 24), 38, 22), GTextOverflowModeFill, GTextAlignmentRight, NULL);
}
static void adj_up(ClickRecognizerRef r, void *c) {
  int before = g.job[s_job];
  k_set_job(&g, s_job, before + STEPS[s_step]);
  if (g.job[s_job] == before) { vibes_short_pulse(); return; }
  layer_mark_dirty(s_adj);
}
static void adj_down(ClickRecognizerRef r, void *c) {
  int before = g.job[s_job];
  k_set_job(&g, s_job, before - STEPS[s_step]);
  if (g.job[s_job] == before) { vibes_short_pulse(); return; }
  layer_mark_dirty(s_adj);
}
static void adj_step(ClickRecognizerRef r, void *c) {
  s_step = (s_step + 1) % 3;
  layer_mark_dirty(s_adj);
}
static void adj_cc(void *ctx) {
  window_single_repeating_click_subscribe(BUTTON_ID_UP, 150, adj_up);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, 150, adj_down);
  window_single_click_subscribe(BUTTON_ID_SELECT, adj_step);
}
static void adj_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_adj = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_adj, adj_draw);
  layer_add_child(root, s_adj);
  window_set_click_config_provider(w, adj_cc);
}
static void adj_unload(Window *w) {
  layer_destroy(s_adj);
  save_game();
  app_timer_register(0, deferred_destroy, w);
}
static void push_adjust(int job) {
  s_job = job;
  Window *w = window_create();
  window_set_background_color(w, GColorBlack);
  window_set_window_handlers(w, (WindowHandlers){.load = adj_load, .unload = adj_unload});
  window_stack_push(w, true);
}

static const char *const TAX_MOOD[4] = {"happy", "content", "grumbling", "furious"};
static void alc_header(char *b, size_t n) {
  k_econ(&g, &s_econ);
  snprintf(b, n, "Idle %d  Food %+d%sGold %+d", k_idle(&g), s_econ.food - s_econ.eat, HDR_SEP, s_econ.gold);
}
static int alc_count(void) { return NJOB + 2; }
static void alc_row(int i, char *t, char *s) {
  k_econ(&g, &s_econ);
  if (i < NJOB) {
    snprintf(t, T_LEN, "%s  %d", JOB_NAME[i], g.job[i]);
    switch (i) {
      case J_FARM: snprintf(s, S_LEN, "+%d food next season", s_econ.food); break;
      case J_WOOD: snprintf(s, S_LEN, "+%d wood", s_econ.wood); break;
      case J_MINE: snprintf(s, S_LEN, "+%d ore", s_econ.ore); break;
      case J_GUARD: snprintf(s, S_LEN, "Power %d  Def %d", k_power(&g), k_defense(&g)); break;
      default: snprintf(s, S_LEN, "+%d knowledge", s_econ.know);
    }
  } else if (i == NJOB) {
    snprintf(t, T_LEN, "Idle  %d", k_idle(&g));
    snprintf(s, S_LEN, "Pop %d / homes %d", g.pop, k_housing(&g));
  } else {
    snprintf(t, T_LEN, "Taxes: %s", TAX_NAME[g.tax]);
    snprintf(s, S_LEN, "Gold +%d, people %s", s_econ.tax, TAX_MOOD[g.tax]);
  }
}
static bool alc_select(int i) {
  if (i < NJOB) push_adjust(i);
  else if (i == NJOB + 1) { g.tax = (uint8_t)((g.tax + 1) % 4); return true; }
  return false;
}
static const Screen ALC_SC = {alc_header, alc_count, alc_row, alc_select};

// ---------------------------------------------------------------- build
static void bld_header(char *b, size_t n) {
  snprintf(b, n, "Wood %d  Ore %d%sGold %d", g.stock[R_WOOD], g.stock[R_ORE], HDR_SEP, (int)g.gold);
}
static int bld_count(void) { return NBLD + 1; }
static void bld_row(int i, char *t, char *s) {
  int w, o, gd;
  bool ok = k_bld_cost(&g, i, &w, &o, &gd);
  if (i == B_WONDER) {
    snprintf(t, T_LEN, "Grand Cathedral %d/%d", g.wonder, WONDER_STAGES);
    if (g.wonder >= WONDER_STAGES) snprintf(s, S_LEN, "Complete!");
    else if (!ok) snprintf(s, S_LEN, "Needs Architecture");
    else snprintf(s, S_LEN, "W%d O%d G%d  WIN", w, o, gd);
    return;
  }
  snprintf(t, T_LEN, "%s  x%d", BLD[i].name, g.bld[i]);
  if (BLD[i].tech >= 0 && !k_has(&g, BLD[i].tech)) snprintf(s, S_LEN, "Needs %s", TECH[BLD[i].tech].name);
  else if (!ok) snprintf(s, S_LEN, "MAX  %s", BLD[i].what);
  else snprintf(s, S_LEN, "W%d O%d G%d %s", w, o, gd, BLD[i].what);
}
static bool bld_select(int i) {
  if (!k_build(&g, i)) { show_text(k_msg); return false; }
  return true;
}
static const Screen BLD_SC = {bld_header, bld_count, bld_row, bld_select};

// ---------------------------------------------------------------- research
static void res_header(char *b, size_t n) {
  k_econ(&g, &s_econ);
  snprintf(b, n, "Knowledge +%d%sBank %d", s_econ.know, HDR_SEP, g.kbank);
}
static int res_count(void) { return NTECH; }
static void res_row(int i, char *t, char *s) {
  snprintf(t, T_LEN, "%s%s", g.res_cur == i ? "> " : "", TECH[i].name);
  if (k_has(&g, i)) snprintf(s, S_LEN, "Known: %s", TECH[i].what);
  else if (k_tech_ready(&g, i)) {
    if (g.prog[i]) snprintf(s, S_LEN, "%d/%d %s", g.prog[i], TECH[i].cost, TECH[i].what);
    else snprintf(s, S_LEN, "Cost %d: %s", TECH[i].cost, TECH[i].what);
  } else {
    int miss = TECH[i].req & ~g.techs, p = 0;
    while (p < NTECH && !((miss >> p) & 1)) p++;
    snprintf(s, S_LEN, "Needs %s", p < NTECH ? TECH[p].name : "?");
  }
}
static bool res_select(int i) {
  if (!k_research(&g, i)) { show_text(k_msg); return false; }
  return true;
}
static const Screen RES_SC = {res_header, res_count, res_row, res_select};

// ---------------------------------------------------------------- diplomacy
static int s_fac;
static void fac_header(char *b, size_t n) {
  char st[32];
  k_fac_status(&g, s_fac, st, sizeof(st));
  snprintf(b, n, "%s\n%s", FAC_NAME[s_fac], st);
}
static int fac_count(void) { return (g.fac[s_fac].flags & F_VASSAL) ? 1 : NDIP; }
static void fac_row(int i, char *t, char *s) { k_dip_label(&g, s_fac, i, t, s); }
static bool fac_select(int i) {
  k_dip(&g, s_fac, i);
  show_text(k_msg);
  return true;
}
static const Screen FAC_SC = {fac_header, fac_count, fac_row, fac_select};

static void dip_header(char *b, size_t n) { snprintf(b, n, "Power %d  Defense %d", k_power(&g), k_defense(&g)); }
static int dip_count(void) { return NF; }
static void dip_row(int i, char *t, char *s) {
  snprintf(t, T_LEN, "%s", FAC_NAME[i]);
  k_fac_status(&g, i, s, S_LEN);
}
static bool dip_select(int i) {
  s_fac = i;
  push_screen(&FAC_SC);
  return false;
}
static const Screen DIP_SC = {dip_header, dip_count, dip_row, dip_select};

// ---------------------------------------------------------------- market
static void mkt_header(char *b, size_t n) { snprintf(b, n, "Gold %d  Market", (int)g.gold); }
static int mkt_count(void) { return NRES * 2; }
static void mkt_row(int i, char *t, char *s) {
  int res = i / 2;
  bool buy = i % 2 == 0;
  snprintf(t, T_LEN, "%s 10 %s", buy ? "Buy" : "Sell", RES_NAME[res]);
  snprintf(s, S_LEN, "%dg  (have %d)", k_price(&g, res, buy), g.stock[res]);
}
static bool mkt_select(int i) {
  if (!k_trade(&g, i / 2, i % 2 == 0)) { vibes_short_pulse(); show_text(k_msg); return false; }
  return true;
}
static const Screen MKT_SC = {mkt_header, mkt_count, mkt_row, mkt_select};

// ---------------------------------------------------------------- confirm new game
static void cfm_header(char *b, size_t n) { snprintf(b, n, "Abandon this reign?"); }
static int cfm_count(void) { return 2; }
static void cfm_row(int i, char *t, char *s) {
  if (i == 0) { strcpy(t, "Yes, start over"); strcpy(s, "Current kingdom is lost"); }
  else strcpy(t, "No, keep ruling");
}
static void intro(void);
static bool cfm_select(int i) {
  if (i == 0) {
    new_game();
    save_game();
    s_after = intro;
    window_stack_pop(true);
    app_timer_register(0, run_after, NULL);
    return false;
  }
  window_stack_pop(true);
  return false;
}
static const Screen CFM_SC = {cfm_header, cfm_count, cfm_row, cfm_select};

// ---------------------------------------------------------------- info texts
static void realm_text(void) {
  Econ e;
  k_econ(&g, &e);
  int sc = k_score(&g);
  SHOWF("YOUR REALM\n%s, Year %d (turn %d/%d)\nPop %d / homes %d\nMood %d  Taxes %s\n"
        "Food %d  Wood %d\nOre %d  Arms %d\n(storage %d)\nGold %d\n"
        "Guards %d: power %d, defense %d\nTechs %d/%d  Buildings %d\nAllies %d  Vassals %d\n"
        "Next season: food %+d, gold %+d\nScore %d: %s",
        SEASON_NAME[g.turn & 3], g.turn / 4 + 1, g.turn, MAX_TURN, g.pop, k_housing(&g), g.mood, TAX_NAME[g.tax],
        g.stock[R_FOOD], g.stock[R_WOOD], g.stock[R_ORE], g.stock[R_ARMS], k_cap(&g), (int)g.gold, g.job[J_GUARD],
        k_power(&g), k_defense(&g), __builtin_popcount(g.techs), NTECH, k_buildings(&g), k_allies(&g), k_vassals(&g),
        e.food - e.eat, e.gold, sc, k_rank(sc));
}
static void goals_text(void) {
  SHOWF("WAYS TO WIN (before turn %d)\n\nWONDER: research Architecture, then build the Grand Cathedral (%d/%d stages, each W%d O%d G%d).\n\n"
        "CONQUEST: crush all 3 neighbours into vassals (%d/3). Attack with guards and arms.\n\n"
        "CONCORD: ally with all 3 at once (%d/3). Needs Diplomacy; gifts keep them friendly.\n\n"
        "GOLDEN AGE: hoard %d gold (have %d).\n\n"
        "LOSE: all die, revolt (mood 0) or the capital falls.\n\n"
        "TIPS: Winter has almost no harvest: stockpile food in autumn. Idle people still eat. "
        "Raiders hit weak realms; guards, arms, walls and allies defend you.",
        MAX_TURN, g.wonder, WONDER_STAGES, WONDER_W, WONDER_O, WONDER_G, k_vassals(&g), k_allies(&g), GOLD_WIN, (int)g.gold);
}
static void intro(void) {
  SHOWF("Hail, my lord!\n\nYou rule a small realm. Each turn is a SEASON; 4 seasons make a year and you have %d turns.\n\n"
        "1. Allocate workers (farms first: winter has no harvest).\n2. Build and research.\n3. Win friends, or enemies, among your neighbours.\n"
        "4. End the season and answer events.\n\nSee Goals for the ways to win.", MAX_TURN);
}

// ---------------------------------------------------------------- hub
enum { A_DEBUG, A_EVENT, A_END, A_ALLOC, A_BUILD, A_RESEARCH, A_DIPLO, A_MARKET, A_REALM, A_GOALS, A_NEW };
static int hub_list(int *a) {
  int n = 0;
#ifdef KINGDOM_DEBUG
  a[n++] = A_DEBUG;
#endif
  if (g.ev) a[n++] = A_EVENT;
  a[n++] = A_END; a[n++] = A_ALLOC; a[n++] = A_BUILD; a[n++] = A_RESEARCH; a[n++] = A_DIPLO;
  a[n++] = A_MARKET; a[n++] = A_REALM; a[n++] = A_GOALS; a[n++] = A_NEW;
  return n;
}
static void hub_header(char *b, size_t n) {
  snprintf(b, n, "Y%d %s  Pop %d%sGold %d", g.turn / 4 + 1, SEASON_NAME[g.turn & 3], g.pop, HDR_SEP, (int)g.gold);
}
static int hub_count(void) { int a[12]; return hub_list(a); }
static void hub_row(int i, char *t, char *s) {
  int a[12];
  hub_list(a);
  k_econ(&g, &s_econ);
  switch (a[i]) {
#ifdef KINGDOM_DEBUG
    case A_DEBUG: strcpy(t, "DEBUG parity run"); strcpy(s, "logs 40 seasons (see sim.py)"); break;
#endif
    case A_EVENT: {
      k_event_text(&g, &s_ev);
      snprintf(t, T_LEN, "! %s", s_ev.title);
      strcpy(s, "Decision needed");
      break;
    }
    case A_END:
      snprintf(t, T_LEN, "End Season %d/%d", g.turn + 1, MAX_TURN);
      if (g.ev) strcpy(s, "Resolve the event first");
      else snprintf(s, S_LEN, "Food %+d  Gold %+d", s_econ.food - s_econ.eat, s_econ.gold);
      break;
    case A_ALLOC: strcpy(t, "Allocate"); snprintf(s, S_LEN, "Idle %d  Taxes %s", k_idle(&g), TAX_NAME[g.tax]); break;
    case A_BUILD: strcpy(t, "Build"); snprintf(s, S_LEN, "W%d O%d  %d built", g.stock[R_WOOD], g.stock[R_ORE], k_buildings(&g)); break;
    case A_RESEARCH:
      strcpy(t, "Research");
      if (g.res_cur != 255) snprintf(s, S_LEN, "%s %d/%d", TECH[g.res_cur].name, g.prog[g.res_cur], TECH[g.res_cur].cost);
      else strcpy(s, "Pick a study!");
      break;
    case A_DIPLO: strcpy(t, "Diplomacy"); snprintf(s, S_LEN, "Allies %d  Vassals %d", k_allies(&g), k_vassals(&g)); break;
    case A_MARKET:
      strcpy(t, "Market");
      if (g.bld[B_MARKET]) snprintf(s, S_LEN, "Buy and sell goods");
      else strcpy(s, "Needs a Market");
      break;
    case A_REALM: strcpy(t, "Realm"); snprintf(s, S_LEN, "Score %d  Mood %d", k_score(&g), g.mood); break;
    case A_GOALS: strcpy(t, "Goals"); strcpy(s, "Ways to win"); break;
    default: {
      strcpy(t, "New Game");
      snprintf(s, S_LEN, "Best score %d", persist_exists(KEY_BEST) ? (int)persist_read_int(KEY_BEST) : 0);
    }
  }
}
static bool hub_select(int i) {
  int a[12];
  hub_list(a);
  switch (a[i]) {
#ifdef KINGDOM_DEBUG
// Parity harness: runs a fixed-seed policy and logs one line per season. `python3 -I tools/sim.py parity` prints the
// same lines from the Python prototype; diff them to prove kingdom.c matches sim.py. Build with -DKINGDOM_DEBUG.
    case A_DEBUG: {
      static const int8_t ORD[11] = {B_HOUSE, B_SAWMILL, B_HOUSE, B_STORE, B_MILL, B_WALLS, B_LIBRARY, B_MARKET, B_BARRACKS, B_SMITHY, B_TEMPLE};
      k_new(&g, 777);
      for (int n = 0; n < 40 && !g.done; n++) {
        if (g.ev) { if (!k_event(&g, g.ev == EV_ULT ? 0 : 1)) k_event(&g, 0); g.ev = 0; }
        int half = k_idle(&g) / 2;
        k_set_job(&g, J_FARM, g.job[J_FARM] + half);
        k_set_job(&g, J_SCHOL, g.job[J_SCHOL] + k_idle(&g) / 2);
        k_set_job(&g, J_WOOD, g.job[J_WOOD] + k_idle(&g));
        if (g.res_cur == 255) for (int t = 0; t < NTECH; t++) if (k_tech_ready(&g, t)) { k_research(&g, t); break; }
        for (int i = 0; i < 11; i++) { int w, o, gd; if (k_bld_cost(&g, ORD[i], &w, &o, &gd) && k_build(&g, ORD[i])) break; }
        for (int f = 0; f < NF; f++) {
          if (g.fac[f].flags & F_VASSAL) continue;
          if (g.fac[f].rel < 10 && g.gold > 200) k_dip(&g, f, D_GIFT);
          else if (g.fac[f].rel >= 10) k_dip(&g, f, D_PACT);
          k_dip(&g, f, D_ALLY);
        }
        k_advance(&g);
        APP_LOG(APP_LOG_LEVEL_INFO, "T%d pop%d mood%d g%d f%d w%d o%d a%d s%d,%d,%d r%d,%d,%d tc%d b%d ev%d d%d", g.turn, g.pop, g.mood,
                (int)g.gold, g.stock[0], g.stock[1], g.stock[2], g.stock[3], g.fac[0].str, g.fac[1].str, g.fac[2].str,
                g.fac[0].rel, g.fac[1].rel, g.fac[2].rel, __builtin_popcount(g.techs), k_buildings(&g), g.ev, g.done);
      }
      save_game();
      break;
    }
#endif
    case A_EVENT: push_screen(&EV_SC); break;
    case A_END: end_season(); break;
    case A_ALLOC: push_screen(&ALC_SC); break;
    case A_BUILD: push_screen(&BLD_SC); break;
    case A_RESEARCH: push_screen(&RES_SC); break;
    case A_DIPLO: push_screen(&DIP_SC); break;
    case A_MARKET:
      if (g.bld[B_MARKET]) push_screen(&MKT_SC);
      else SHOWF("Build a Market first (needs Coinage research).");
      break;
    case A_REALM: realm_text(); break;
    case A_GOALS: goals_text(); break;
    default: push_screen(&CFM_SC);
  }
  return false;
}
static const Screen HUB_SC = {hub_header, hub_count, hub_row, hub_select};

// ---------------------------------------------------------------- app
static void init(void) {
  load_game();
  push_screen(&HUB_SC);
  if (g.turn == 0) intro();
}
static void deinit(void) { save_game(); }

int main(void) {
  init();
  app_event_loop();
  deinit();
}
