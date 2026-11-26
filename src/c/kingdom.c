// Kingdom - game rules (no Pebble dependencies). Mirrors tools/sim.py: keep the two in sync.
#include "kingdom.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

char k_msg[520];
char k_report[560];

#define APPENDN(buf, n, ...) do { size_t l_ = strlen(buf); if (l_ < (size_t)(n) - 1) snprintf((buf) + l_, (n) - l_, __VA_ARGS__); } while (0)
#define REPORT(...) APPENDN(k_report, sizeof(k_report), __VA_ARGS__)
#define MSG(...) snprintf(k_msg, sizeof(k_msg), __VA_ARGS__)
#define MSGA(...) APPENDN(k_msg, sizeof(k_msg), __VA_ARGS__)

const char *const JOB_NAME[NJOB] = {"Farmers", "Woodcutters", "Miners", "Guards", "Scholars"};
const char *const RES_NAME[NRES] = {"Food", "Wood", "Ore", "Arms"};
const char *const TAX_NAME[4] = {"Low", "Normal", "High", "Cruel"};
const char *const SEASON_NAME[4] = {"Spring", "Summer", "Autumn", "Winter"};
const char *const FAC_NAME[NF] = {"Northmark", "Sunhaven", "Ironhold"};
const uint8_t FAC_ALLY_REL[NF] = {88, 65, 76};

typedef struct { int16_t str0; int8_t rel0; uint8_t aggr, grow, trade; } FacDef;
static const FacDef FD[NF] = {
  {34, -10, 70, 40, 6},    // Northmark: warlike
  {26, 15, 20, 30, 10},    // Sunhaven: merchants
  {38, 0, 45, 35, 8},      // Ironhold: dwarves
};

const BldDef BLD[NBLD] = {
  {"House",      20,  0,  10, 20, -1,       "+8 homes"},
  {"Storehouse", 40, 10,  20,  4, T_MASONRY, "+100 storage"},
  {"Mill",       30, 10,  25,  4, T_IRRIG,   "+12% food"},
  {"Sawmill",    20, 15,  25,  4, -1,        "+15% wood"},
  {"Smithy",     30, 40,  40,  4, T_METAL,   "3 ore -> 2 arms"},
  {"Market",     40, 10,  60,  3, T_COIN,    "+10% tax, trade"},
  {"Library",    40, 10,  80,  3, T_WRITE,   "+30% research"},
  {"Barracks",   40, 30,  60,  3, T_DRILL,   "+40% army"},
  {"Walls",      20, 60,  40,  5, T_MASONRY, "+12 defense"},
  {"Temple",     40, 40, 100,  3, T_WRITE,   "+8 mood"},
};

#define M(t) (1u << (t))
const TechDef TECH[NTECH] = {
  {"Irrigation",    40, 0,                        "Farms +20%, Mill"},
  {"Crop Rotation", 90, M(T_IRRIG),               "Farms +25%"},
  {"Masonry",       40, 0,                        "Walls, Storehouse"},
  {"Metalworking",  70, 0,                        "Smithy"},
  {"Engineering",  120, M(T_MASONRY) | M(T_METAL), "Ore +25%, homes +4"},
  {"Drill",         50, 0,                        "Barracks"},
  {"Steel",        110, M(T_DRILL) | M(T_METAL),   "Army +25%, arms +50%"},
  {"Coinage",       50, 0,                        "Market"},
  {"Banking",      100, M(T_COIN),                "Tax +25%"},
  {"Writing",       45, 0,                        "Library, Temple"},
  {"Diplomacy",     90, M(T_WRITE),               "Alliances"},
  {"Architecture", 250, M(T_MASONRY) | M(T_WRITE), "Grand Cathedral"},
};

static const int FOOD_SEASON[4] = {100, 130, 160, 10};
static const int TAXR[4] = {50, 100, 150, 220};
static const int TAXMOOD[4] = {12, 0, -12, -30};
static const int BASE_PRICE[NRES] = {12, 18, 25, 60};          // per batch of 10
static const int PRICE_FOOD[4] = {100, 80, 60, 200};
static const int PRICE_WOOD[4] = {100, 100, 100, 130};

// ------------------------------------------------------------------ helpers
static uint32_t rnd(K *k, uint32_t n) {
  k->rng = k->rng * 1664525u + 1013904223u;
  return (k->rng >> 16) % n;
}
static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }   // floor division like Python's //
static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

bool k_has(const K *k, int t) { return (k->techs >> t) & 1; }
int k_idle(const K *k) {
  int s = 0;
  for (int i = 0; i < NJOB; i++) s += k->job[i];
  return k->pop - s;
}
int k_housing(const K *k) { return 30 + (8 + (k_has(k, T_ENGIN) ? 4 : 0)) * k->bld[B_HOUSE]; }
int k_cap(const K *k) { return 150 + 100 * k->bld[B_STORE]; }
int k_power(const K *k) {
  int g = k->job[J_GUARD], armed = imin(k->stock[R_ARMS], g);
  return (g + armed) * (100 + 40 * k->bld[B_BARRACKS] + (k_has(k, T_STEEL) ? 25 : 0)) / 100;
}
int k_allies(const K *k) {
  int n = 0;
  for (int i = 0; i < NF; i++) if (k->fac[i].flags & F_ALLY) n++;
  return n;
}
int k_vassals(const K *k) {
  int n = 0;
  for (int i = 0; i < NF; i++) if (k->fac[i].flags & F_VASSAL) n++;
  return n;
}
int k_defense(const K *k) {
  int d = k_power(k) + 12 * k->bld[B_WALLS] * (k_has(k, T_ENGIN) ? 3 : 2) / 2;
  for (int i = 0; i < NF; i++) if (k->fac[i].flags & F_ALLY) d += k->fac[i].str / 5;
  return d;
}
int k_buildings(const K *k) {
  int n = 0;
  for (int i = 0; i < NBLD; i++) n += k->bld[i];
  return n;
}
static int ntechs(const K *k) {
  int n = 0;
  for (int i = 0; i < NTECH; i++) n += k_has(k, i);
  return n;
}
int k_score(const K *k) {
  return k->pop * 3 + (k->gold > 0 ? (int)(k->gold / 5) : 0) + ntechs(k) * 30 + k_buildings(k) * 8 + k_vassals(k) * 200 +
         k_allies(k) * 80 + k->wonder * 50 + (k->done > 0 && k->done < 10 ? 1000 : 0);
}
const char *k_rank(int s) {
  if (s < 300) return "Hamlet Elder";
  if (s < 800) return "Village Chief";
  if (s < 1500) return "Baron";
  if (s < 2500) return "Count";
  if (s < 4000) return "Duke";
  if (s < 6000) return "King";
  return "Emperor";
}

void k_new(K *k, uint32_t seed) {
  memset(k, 0, sizeof(*k));
  k->ver = SAVE_VER;
  k->rng = seed * 2654435761u + 12345u;
  if (!k->rng) k->rng = 1;
  k->tax = 1;
  k->res_cur = 255;
  k->pop = 26;
  k->job[J_FARM] = 10; k->job[J_WOOD] = 6; k->job[J_MINE] = 4; k->job[J_GUARD] = 4;
  k->gold = 120;
  k->stock[R_FOOD] = 100; k->stock[R_WOOD] = 60; k->stock[R_ORE] = 30;
  k->mood = 60;
  for (int i = 0; i < NF; i++) { k->fac[i].str = FD[i].str0; k->fac[i].rel = FD[i].rel0; }
  for (int i = 0; i < NRES; i++) k->mp[i] = 100;
}

// ------------------------------------------------------------------ economy
void k_econ(const K *k, Econ *e) {
  int s = k->turn & 3;
  int mp = k->mood < 30 ? 75 : (k->mood >= 75 ? 110 : 100);
  int fm = 100 + (k_has(k, T_IRRIG) ? 20 : 0) + (k_has(k, T_ROT) ? 25 : 0) + 12 * k->bld[B_MILL];
  e->food = k->job[J_FARM] * 4 * FOOD_SEASON[s] * fm * mp / 1000000;
  e->wood = k->job[J_WOOD] * 4 * (s == 3 ? 70 : 100) * (100 + 15 * k->bld[B_SAWMILL]) * mp / 1000000;
  e->ore = k->job[J_MINE] * 3 * (k_has(k, T_ENGIN) ? 125 : 100) * mp / 10000;
  int n = imin(k->bld[B_SMITHY], (k->stock[R_ORE] + e->ore) / 3);
  e->ore_used = n * 3;
  e->arms = n * (k_has(k, T_STEEL) ? 3 : 2);
  e->know = k->job[J_SCHOL] * 2 * (100 + 30 * k->bld[B_LIBRARY]) / 100;
  e->eat = k->pop;
  int mk = 100 + 10 * k->bld[B_MARKET] + (k_has(k, T_BANK) ? 25 : 0);
  e->tax = k->pop * TAXR[k->tax] * mk / 10000;
  int trade = 0;
  for (int i = 0; i < NF; i++) {
    const Fac *f = &k->fac[i];
    if (f->flags & F_VASSAL) trade += 5 + FD[i].trade;
    else if ((f->flags & F_PACT) && !(f->flags & F_WAR)) trade += FD[i].trade * (100 + 10 * k->bld[B_MARKET]) / 100;
  }
  e->trade = trade;
  e->upkeep = k->job[J_GUARD] / 2;
  e->gold = e->tax + trade - e->upkeep;
  int tgt = 55 + TAXMOOD[k->tax] + 8 * k->bld[B_TEMPLE];
  if (k_idle(k) * 4 > k->pop) tgt -= 6;
  for (int i = 0; i < NF; i++) if ((k->fac[i].flags & F_WAR) && !(k->fac[i].flags & F_VASSAL)) { tgt -= 5; break; }
  e->mood_target = tgt;
}

bool k_bld_cost(const K *k, int b, int *w, int *o, int *g) {
  if (b == B_WONDER) {
    *w = WONDER_W; *o = WONDER_O; *g = WONDER_G;
    return k_has(k, T_ARCH) && k->wonder < WONDER_STAGES;
  }
  const BldDef *d = &BLD[b];
  int m = 100 + 25 * k->bld[b];
  *w = d->w * m / 100; *o = d->o * m / 100; *g = d->g * m / 100;
  if (d->tech >= 0 && !k_has(k, d->tech)) return false;
  return k->bld[b] < d->max;
}
bool k_tech_ready(const K *k, int t) { return !k_has(k, t) && (k->techs & TECH[t].req) == TECH[t].req; }

int k_price(const K *k, int res, bool buy) {
  int s = k->turn & 3, p = BASE_PRICE[res];
  if (res == R_FOOD) p = p * PRICE_FOOD[s] / 100;
  if (res == R_WOOD) p = p * PRICE_WOOD[s] / 100;
  p = p * k->mp[res] / 100;
  int pacts = 0;
  for (int i = 0; i < NF; i++) if ((k->fac[i].flags & (F_PACT | F_ALLY)) && !(k->fac[i].flags & F_WAR)) pacts++;
  return buy ? p * (100 - 4 * pacts) / 100 : p * (60 + 5 * pacts) / 100;
}

// ------------------------------------------------------------------ actions
bool k_set_job(K *k, int job, int n) {
  int cur = k->job[job];
  k->job[job] = clampi(n, 0, cur + k_idle(k));
  return true;
}

bool k_build(K *k, int b) {
  int w, o, g;
  const char *name = b == B_WONDER ? "Grand Cathedral" : BLD[b].name;
  if (!k_bld_cost(k, b, &w, &o, &g)) {
    if (b == B_WONDER) MSG(k->wonder >= WONDER_STAGES ? "Cathedral complete." : "Research Architecture first.");
    else if (BLD[b].tech >= 0 && !k_has(k, BLD[b].tech)) MSG("Research %s first.", TECH[BLD[b].tech].name);
    else MSG("No more %s allowed.", name);
    return false;
  }
  if (k->stock[R_WOOD] < w || k->stock[R_ORE] < o || k->gold < g) {
    MSG("Need %d wood, %d ore, %d gold for the %s.", w, o, g, name);
    return false;
  }
  k->stock[R_WOOD] -= w; k->stock[R_ORE] -= o; k->gold -= g;
  if (b == B_WONDER) k->wonder++;
  else k->bld[b]++;
  MSG("Built: %s.", name);
  return true;
}

bool k_research(K *k, int t) {
  if (k_has(k, t)) { MSG("%s is already known.", TECH[t].name); return false; }
  if (!k_tech_ready(k, t)) { MSG("%s needs earlier technologies.", TECH[t].name); return false; }
  k->res_cur = t;
  MSG("Scholars now study %s.", TECH[t].name);
  return true;
}

bool k_trade(K *k, int res, bool buy) {
  int p = k_price(k, res, buy);
  if (buy) {
    if (k->gold < p) { MSG("Not enough gold."); return false; }
    if (k->stock[res] + 10 > (res == R_ARMS ? 200 : k_cap(k))) { MSG("No room to store it."); return false; }
    k->gold -= p; k->stock[res] += 10; k->mp[res] = imin(250, k->mp[res] + 8);
  } else {
    if (k->stock[res] < 10) { MSG("Not enough %s.", RES_NAME[res]); return false; }
    k->gold += p; k->stock[res] -= 10; k->mp[res] = imax(40, k->mp[res] - 8);
  }
  return true;
}

// resolve a raid on the realm; appends the outcome to out. Returns true if repelled.
static bool raid(K *k, int f, bool war, char *out, size_t on) {
  Fac *F = &k->fac[f];
  int d = k_defense(k) * (80 + (int)rnd(k, 41)) / 100;
  int a = F->str * (80 + (int)rnd(k, 41)) / 100;
  if (d >= a) {
    F->str = imax(1, F->str - 6);
    APPENDN(out, on, "%s raiders were repelled!\n", FAC_NAME[f]);
    return true;
  }
  int loss = k->pop * 5 / 100 + 1;
  k->gold -= k->gold / 4;
  k->stock[R_FOOD] -= k->stock[R_FOOD] / 4;
  k->stock[R_ORE] -= k->stock[R_ORE] / 5;
  k->pop -= loss;
  k->mood -= 6;
  APPENDN(out, on, "%s raided us! Lost gold, food, ore and %d people.\n", FAC_NAME[f], loss);
  if (war && k_defense(k) * 4 < F->str && rnd(k, 100) < 35) k->done = LOSE_FALL;
  return false;
}

static void fight(K *k, int f) {
  Fac *F = &k->fac[f];
  int g = k->job[J_GUARD];
  k->acted = 1;
  if (F->flags & F_ALLY) { F->rel = (int8_t)imax(-100, F->rel - 40); k->mood -= 5; }
  F->flags &= ~(F_PACT | F_ALLY);
  F->flags |= F_WAR;
  F->rel = (int8_t)imax(-100, F->rel - 30);
  int mine = k_power(k) * (80 + (int)rnd(k, 41)) / 100;
  int theirs = F->str * (80 + (int)rnd(k, 41)) / 100;
  bool win = mine > theirs;
  int lost = imax(1, g * (win ? 15 : 30) / 100);
  k->stock[R_ARMS] = (int16_t)imax(0, k->stock[R_ARMS] - g / 4);
  k->pop -= lost;
  k->job[J_GUARD] -= lost;
  if (win) {
    F->str -= mine / 4 + 2;
    int loot = 20 + imax(0, F->str) / 2;
    k->gold += loot;
    MSG("VICTORY over %s! Looted %d gold, lost %d guards.", FAC_NAME[f], loot, lost);
    if (F->str <= 0) {
      F->str = 0;
      F->flags = F_VASSAL;
      MSGA("\n%s is crushed and becomes your vassal!", FAC_NAME[f]);
    } else MSGA("\nTheir strength falls to %d.", F->str);
  } else {
    k->mood -= 5;
    MSG("DEFEAT! %s held. Lost %d guards.", FAC_NAME[f], lost);
  }
}

bool k_dip(K *k, int f, int a) {
  Fac *F = &k->fac[f];
  int fl = F->flags;
  if (fl & F_VASSAL) { MSG("%s is your vassal.", FAC_NAME[f]); return false; }
  switch (a) {
    case D_GIFT: {
      if (k->gold < 50) { MSG("A gift costs 50 gold."); return false; }
      int gain = imax(2, 10 - fdiv(F->rel, 10));
      k->gold -= 50;
      F->rel = (int8_t)imin(100, F->rel + gain);
      MSG("%s is pleased. Relations %+d (now %d).", FAC_NAME[f], gain, F->rel);
      return true;
    }
    case D_PACT:
      if (fl & F_WAR) { MSG("Not while at war."); return false; }
      if (fl & F_PACT) { MSG("Pact already in force."); return false; }
      if (F->rel < 10) { MSG("They don't trust us yet (need relations 10+)."); return false; }
      if (k->gold < 40) { MSG("A pact costs 40 gold."); return false; }
      k->gold -= 40;
      F->flags |= F_PACT;
      MSG("Trade pact signed with %s.", FAC_NAME[f]);
      return true;
    case D_ALLY:
      if (!k_has(k, T_DIPLO)) { MSG("Research Diplomacy first."); return false; }
      if (fl & F_ALLY) { MSG("Already allies."); return false; }
      if (fl & F_WAR) { MSG("Not while at war."); return false; }
      if (!(fl & F_PACT)) { MSG("Sign a trade pact first."); return false; }
      if (F->rel < FAC_ALLY_REL[f]) { MSG("%s wants relations %d+ (now %d).", FAC_NAME[f], FAC_ALLY_REL[f], F->rel); return false; }
      if (k->gold < 250) { MSG("An alliance costs 250 gold."); return false; }
      k->gold -= 250;
      F->flags |= F_ALLY;
      MSG("%s is now your ally! Keep relations up with gifts.", FAC_NAME[f]);
      return true;
    case D_TRIBUTE: {
      if (fl & F_ALLY) { MSG("You can't bully an ally."); return false; }
      if (k->acted) { MSG("The army already marched this season."); return false; }
      if (k_power(k) * 100 < F->str * 120) { MSG("Too weak: need 120%% of their strength (%d vs %d).", k_power(k), F->str); return false; }
      int gain = 30 + F->str / 2;
      k->gold += gain;
      F->rel = (int8_t)(F->rel - 25);
      k->acted = 1;
      F->flags &= ~F_PACT;
      if (F->rel < -30) F->flags |= F_WAR;
      MSG("%s pays %d gold in tribute, seething.%s", FAC_NAME[f], gain, (F->flags & F_WAR) ? "\nThey declare war!" : "");
      return true;
    }
    case D_ATTACK:
      if (k->acted) { MSG("The army already marched this season."); return false; }
      if (k->job[J_GUARD] < 1) { MSG("You have no guards."); return false; }
      fight(k, f);
      return true;
    default: {   // D_PEACE
      int c = 30 + F->str / 2;
      if (!(fl & F_WAR)) { MSG("Not at war."); return false; }
      if (k->gold < c) { MSG("Peace costs %d gold.", c); return false; }
      k->gold -= c;
      F->flags &= ~F_WAR;
      F->rel = (int8_t)imax(F->rel, -5);
      MSG("Peace with %s for %d gold.", FAC_NAME[f], c);
      return true;
    }
  }
}

bool k_dip_label(const K *k, int f, int a, char *t, char *s) {
  const Fac *F = &k->fac[f];
  int fl = F->flags;
  s[0] = 0;
  if (fl & F_VASSAL) {
    if (a == 0) { snprintf(t, 28, "Vassal state"); snprintf(s, 44, "Pays %d gold/season", 5 + FD[f].trade); }
    else snprintf(t, 28, "-");
    return false;
  }
  switch (a) {
    case D_GIFT:
      snprintf(t, 28, "Send gift $50");
      snprintf(s, 44, "Relations +%d", imax(2, 10 - fdiv(F->rel, 10)));
      return k->gold >= 50;
    case D_PACT:
      snprintf(t, 28, "Trade pact $40");
      if (fl & F_PACT) snprintf(s, 44, "Active: +%dg/season", FD[f].trade);
      else if (fl & F_WAR) snprintf(s, 44, "Not at war!");
      else if (F->rel < 10) snprintf(s, 44, "Need relations 10+");
      else snprintf(s, 44, "+%dg/season, cheap trade", FD[f].trade);
      return !(fl & (F_PACT | F_WAR)) && F->rel >= 10;
    case D_ALLY:
      snprintf(t, 28, "Alliance $250");
      if (fl & F_ALLY) snprintf(s, 44, "Allied: +%d defense", F->str / 5);
      else if (!k_has(k, T_DIPLO)) snprintf(s, 44, "Needs Diplomacy tech");
      else if (!(fl & F_PACT)) snprintf(s, 44, "Needs a trade pact");
      else snprintf(s, 44, "Needs relations %d+", FAC_ALLY_REL[f]);
      return k_has(k, T_DIPLO) && (fl & F_PACT) && !(fl & (F_ALLY | F_WAR)) && F->rel >= FAC_ALLY_REL[f];
    case D_TRIBUTE:
      snprintf(t, 28, "Demand tribute");
      if (k_power(k) * 100 < F->str * 120) snprintf(s, 44, "Need power %d (have %d)", F->str * 120 / 100, k_power(k));
      else snprintf(s, 44, "Gain %dg, relations -25", 30 + F->str / 2);
      return !(fl & F_ALLY) && k_power(k) * 100 >= F->str * 120;
    case D_ATTACK:
      snprintf(t, 28, (fl & F_ALLY) ? "Betray & attack" : "Attack!");
      snprintf(s, 44, "Power %d vs %d", k_power(k), F->str);
      return !k->acted && k->job[J_GUARD] > 0;
    default:
      snprintf(t, 28, "Sue for peace");
      if (fl & F_WAR) snprintf(s, 44, "Costs %d gold", 30 + F->str / 2);
      else snprintf(s, 44, "Not at war");
      return (fl & F_WAR) != 0;
  }
}

void k_fac_status(const K *k, int f, char *b, int n) {
  const Fac *F = &k->fac[f];
  const char *st = (F->flags & F_VASSAL) ? "Vassal" : (F->flags & F_WAR) ? "WAR" : (F->flags & F_ALLY) ? "Ally" :
                   (F->flags & F_PACT) ? "Pact" : "Neutral";
  if (F->flags & F_VASSAL) snprintf(b, n, "%s", st);
  else snprintf(b, n, "%s Rel %d Str %d", st, F->rel, F->str);
}

// ------------------------------------------------------------------ events
static void make_event(K *k) {
  static const uint8_t EVW[NEV] = {0, 10, 10, 10, 8, 10, 0, 8, 8, 8, 0};
  int w[NEV], tot = 0;
  for (int i = 1; i < NEV; i++) {
    w[i] = EVW[i];
    if (i == EV_REFUGEES) w[i] = k->pop < k_housing(k) - 4 ? 10 : 0;
    if (i == EV_PLAGUE && k->pop < 20) w[i] = 0;
    tot += w[i];
  }
  int r = (int)rnd(k, tot), ev = 1;
  for (; ev < NEV; ev++) {
    if (r < w[ev]) break;
    r -= w[ev];
  }
  k->ev = ev;
  k->ev_a = 0;
  switch (ev) {
    case EV_PLAGUE: k->ev_n = 40 + k->pop / 2; break;
    case EV_DROUGHT: k->ev_n = 30 + k->pop / 2; break;
    case EV_CARAVAN: k->ev_n = 50; k->ev_a = (uint8_t)rnd(k, 3); break;
    case EV_SCHOLARS: k->ev_n = 40; break;
    case EV_BANDITS: k->ev_n = 35; break;
    case EV_REFUGEES: k->ev_n = 6 + (int)rnd(k, 8); break;
    case EV_FESTIVAL: k->ev_n = 40; break;
    case EV_VEIN: k->ev_n = 30; break;
    default: k->ev_n = 50; break;   // preacher
  }
}

void k_event_text(const K *k, EvText *t) {
  int n = k->ev_n;
  memset(t, 0, sizeof(*t));
  static const char *const CAR_GOOD[3] = {"ore", "timber", "grain"};
  static const int CAR_AMT[3] = {40, 45, 60};
  switch (k->ev) {
    case EV_PLAGUE:
      snprintf(t->title, 24, "Plague!");
      snprintf(t->desc, 180, "Sickness spreads through the lower streets. Healers say they can contain it, for a price.");
      snprintf(t->a, 28, "Hire healers $%d", n); snprintf(t->as, 44, "Saves the people");
      snprintf(t->b, 28, "Quarantine"); snprintf(t->bs, 44, "Lose ~12%% pop, mood -5");
      break;
    case EV_DROUGHT:
      snprintf(t->title, 24, "Drought");
      snprintf(t->desc, 180, "Crops wither under a merciless sun. Grain merchants offer relief.");
      snprintf(t->a, 28, "Buy grain $%d", n); snprintf(t->as, 44, "+40 food");
      snprintf(t->b, 28, "Ration food"); snprintf(t->bs, 44, "Lose 30%% food, mood -3");
      break;
    case EV_CARAVAN:
      snprintf(t->title, 24, "Merchant caravan");
      snprintf(t->desc, 180, "A caravan camps outside the walls, hawking %s at a fair price.", CAR_GOOD[k->ev_a]);
      snprintf(t->a, 28, "Buy %s $%d", CAR_GOOD[k->ev_a], n); snprintf(t->as, 44, "+%d %s", CAR_AMT[k->ev_a], CAR_GOOD[k->ev_a]);
      snprintf(t->b, 28, "Wave them on"); snprintf(t->bs, 44, "Nothing happens");
      break;
    case EV_SCHOLARS:
      snprintf(t->title, 24, "Wandering scholars");
      snprintf(t->desc, 180, "A band of learned travellers seeks a patron. They would share their notes for board and lodging.");
      snprintf(t->a, 28, "Host them $%d", n); snprintf(t->as, 44, "+%d knowledge", 35 + 10 * k->bld[B_LIBRARY]);
      snprintf(t->b, 28, "Send away"); snprintf(t->bs, 44, "Nothing happens");
      break;
    case EV_BANDITS:
      snprintf(t->title, 24, "Bandits!");
      snprintf(t->desc, 180, "Outlaws block the trade road and demand a toll. Your guards itch for a fight.");
      snprintf(t->a, 28, "Pay the toll $%d", n); snprintf(t->as, 44, "Safe, but poorer");
      snprintf(t->b, 28, "Send guards"); snprintf(t->bs, 44, "Need power %d (have %d)", 20 + k->turn / 2, k_power(k));
      break;
    case EV_REFUGEES:
      snprintf(t->title, 24, "Refugees");
      snprintf(t->desc, 180, "%d weary refugees beg for shelter at the gate.", n);
      snprintf(t->a, 28, "Welcome them"); snprintf(t->as, 44, "+%d pop, -%d food", n, n * 2);
      snprintf(t->b, 28, "Turn away"); snprintf(t->bs, 44, "Mood -3");
      break;
    case EV_FESTIVAL:
      snprintf(t->title, 24, "Festival demanded");
      snprintf(t->desc, 180, "The people clamour for a harvest feast. Refusing will sour tempers.");
      snprintf(t->a, 28, "Hold feast $%d", n); snprintf(t->as, 44, "Mood +15, -20 food");
      snprintf(t->b, 28, "Refuse"); snprintf(t->bs, 44, "Mood -6");
      break;
    case EV_VEIN:
      snprintf(t->title, 24, "Rich vein!");
      snprintf(t->desc, 180, "Miners strike a seam of rich ore. Shoring up the tunnels will pay off.");
      snprintf(t->a, 28, "Expand mine $%d", n); snprintf(t->as, 44, "+70 ore");
      snprintf(t->b, 28, "Quietly mine"); snprintf(t->bs, 44, "+25 ore");
      break;
    case EV_PREACHER:
      snprintf(t->title, 24, "Fiery preacher");
      snprintf(t->desc, 180, "A preacher denounces your rule in the market square, and the crowd is listening.");
      snprintf(t->a, 28, "Jail him"); snprintf(t->as, 44, "Mood -5");
      snprintf(t->b, 28, "Fund a chapel $%d", n); snprintf(t->bs, 44, "Mood +10");
      break;
    case EV_ULT:
      snprintf(t->title, 24, "Ultimatum!");
      snprintf(t->desc, 180, "Envoys from %s demand %d gold or face their army. Their strength is %d against our defense of %d.",
               FAC_NAME[k->ev_a], n, k->fac[k->ev_a].str, k_defense(k));
      snprintf(t->a, 28, "Pay %d gold", n); snprintf(t->as, 44, "Relations +8");
      snprintf(t->b, 28, "Refuse"); snprintf(t->bs, 44, "Defense %d vs %d", k_defense(k), k->fac[k->ev_a].str);
      break;
    default: break;
  }
}

bool k_event(K *k, int opt) {
  int n = k->ev_n;
  bool a = opt == 0;
#define NEED(c) do { if (k->gold < (c)) { MSG("Not enough gold (%d needed).", (int)(c)); return false; } } while (0)
  switch (k->ev) {
    case EV_PLAGUE:
      if (a) { NEED(n); k->gold -= n; k->mood += 2; MSG("The healers contain the plague."); }
      else { int d = k->pop * 12 / 100 + 1; k->pop -= d; k->mood -= 5; MSG("The quarantine saves the rest, but %d died.", d); }
      break;
    case EV_DROUGHT:
      if (a) { NEED(n); k->gold -= n; k->stock[R_FOOD] += 40; MSG("Imported grain fills the granaries."); }
      else { k->stock[R_FOOD] -= k->stock[R_FOOD] * 30 / 100; k->mood -= 3; MSG("Rationing lasts the season. Many go hungry."); }
      break;
    case EV_CARAVAN: {
      static const int8_t RS[3] = {R_ORE, R_WOOD, R_FOOD};
      static const int CAR_AMT[3] = {40, 45, 60};
      if (a) { NEED(n); k->gold -= n; k->stock[RS[k->ev_a]] += CAR_AMT[k->ev_a]; MSG("A fine bargain."); }
      else MSG("The caravan rolls on.");
      break;
    }
    case EV_SCHOLARS:
      if (a) { NEED(n); k->gold -= n; k->kbank += 35 + 10 * k->bld[B_LIBRARY]; MSG("The scholars share their notes."); }
      else MSG("The scholars wander off.");
      break;
    case EV_BANDITS:
      if (a) { NEED(n); k->gold -= n; MSG("The bandits take the toll and vanish."); }
      else if (k_power(k) * (80 + (int)rnd(k, 41)) / 100 >= 20 + k->turn / 2) { k->gold += 20; MSG("Your guards rout the bandits! +20 gold loot."); }
      else {
        k->job[J_GUARD] = (int16_t)imax(0, k->job[J_GUARD] - 2); k->pop -= 2; k->gold = imax(0, (int)k->gold - 25);
        MSG("The guards are beaten back. 2 lost, 25 gold stolen.");
      }
      break;
    case EV_REFUGEES:
      if (a) {
        int m = imin(n, imax(0, k_housing(k) - k->pop));
        k->pop += m; k->stock[R_FOOD] = (int16_t)imax(0, k->stock[R_FOOD] - n * 2); k->mood += 2;
        MSG("%d refugees settle in.", m);
      } else { k->mood -= 3; MSG("The refugees move on, cursing you."); }
      break;
    case EV_FESTIVAL:
      if (a) { NEED(n); k->gold -= n; k->stock[R_FOOD] = (int16_t)imax(0, k->stock[R_FOOD] - 20); k->mood += 15; MSG("A joyous feast! Spirits soar."); }
      else { k->mood -= 6; MSG("The people grumble."); }
      break;
    case EV_VEIN:
      if (a) { NEED(n); k->gold -= n; k->stock[R_ORE] += 70; MSG("The seam yields a fortune in ore."); }
      else { k->stock[R_ORE] += 25; MSG("The miners quietly fill their carts."); }
      break;
    case EV_PREACHER:
      if (a) { k->mood -= 5; MSG("The preacher is jailed. Citizens mutter."); }
      else { NEED(n); k->gold -= n; k->mood += 10; MSG("The chapel pleases the faithful."); }
      break;
    case EV_ULT: {
      Fac *F = &k->fac[k->ev_a];
      if (a) {
        int pay = imin((int)k->gold, n);
        k->gold -= pay;
        F->rel = (int8_t)imin(100, F->rel + 8);
        MSG("You pay %d gold. %s withdraws.", pay, FAC_NAME[k->ev_a]);
      } else {
        F->rel = (int8_t)(F->rel - 10);
        if (F->rel < -30) F->flags |= F_WAR;
        k_msg[0] = 0;
        raid(k, k->ev_a, false, k_msg, sizeof(k_msg));
        if (F->flags & F_WAR) MSGA("%s declares war!", FAC_NAME[k->ev_a]);
      }
      break;
    }
    default: break;
  }
  k->mood = (int16_t)clampi(k->mood, 0, 100);
  if (k->pop < 1) { k->pop = 0; if (!k->done) k->done = LOSE_DEAD; }
  k->ev = 0;
  return true;
}

// ------------------------------------------------------------------ the turn
bool k_advance(K *k) {
  if (k->ev || k->done) return false;
  Econ e;
  k_econ(k, &e);
  int s = k->turn & 3;
  int f0 = k->stock[R_FOOD], w0 = k->stock[R_WOOD], o0 = k->stock[R_ORE], pop0 = k->pop;
  int32_t g0 = k->gold;
  k_report[0] = 0;
  REPORT("%s, Year %d\n", SEASON_NAME[s], k->turn / 4 + 1);

  char notes[260];
  notes[0] = 0;
#define NOTE(...) APPENDN(notes, sizeof(notes), __VA_ARGS__)

  int r = (int)rnd(k, 100);
  if (k->turn > 1) {
    if (r < 6) { k->stock[R_WOOD] = (int16_t)(k->stock[R_WOOD] * 65 / 100); NOTE("Fire in the lumberyard!\n"); }
    else if (r < 12) { k->stock[R_FOOD] = (int16_t)(k->stock[R_FOOD] * 70 / 100); NOTE("Blight rots the stores.\n"); }
    else if (r < 17) { e.food += 40; NOTE("Bountiful harvest! +40 food.\n"); }
    else if (r < 20) { int d = k->pop / 12; k->pop -= d; NOTE("Earthquake! %d died.\n", d); }
  }
  k->stock[R_FOOD] += e.food - e.eat;
  k->stock[R_WOOD] += e.wood;
  k->stock[R_ORE] += e.ore - e.ore_used;
  k->stock[R_ARMS] = (int16_t)(k->stock[R_ARMS] * 90 / 100 + e.arms);
  int starve = 0;
  if (k->stock[R_FOOD] < 0) {
    starve = (-k->stock[R_FOOD]) / 2 + 1;
    k->stock[R_FOOD] = 0;
    k->pop -= starve;
    k->mood -= 8;
    NOTE("FAMINE! %d starved.\n", starve);
  }
  for (int i = 0; i < 3; i++) {
    if (k->stock[i] > k_cap(k)) { NOTE("%s storage full: surplus lost.\n", RES_NAME[i]); k->stock[i] = (int16_t)k_cap(k); }
  }
  k->stock[R_ARMS] = (int16_t)imin(k->stock[R_ARMS], 200);
  k->gold += e.gold;
  if (k->gold < 0) {
    k->gold = 0;
    k->job[J_GUARD] = (int16_t)imax(0, k->job[J_GUARD] - 2);
    k->mood -= 3;
    NOTE("Treasury empty! Guards desert.\n");
  }
  // research
  k->kbank += e.know;
  int t = k->res_cur;
  if (t != 255 && k_tech_ready(k, t)) {
    k->prog[t] += k->kbank;
    k->kbank = 0;
    if (k->prog[t] >= TECH[t].cost) {
      k->kbank = (int16_t)(k->prog[t] - TECH[t].cost);
      k->prog[t] = (uint16_t)TECH[t].cost;
      k->techs |= (uint16_t)(1u << t);
      k->res_cur = 255;
      NOTE("Discovered %s!\n", TECH[t].name);
    }
  }
  // mood
  int d = e.mood_target - k->mood;
  k->mood += abs(d) >= 3 ? fdiv(d, 3) : (d > 0 ? 1 : d < 0 ? -1 : 0);
  // growth
  if (!starve && k->pop < k_housing(k)) {
    int gr = imax(1, k->pop * (k->mood >= 50 ? 8 : 4) / 100);
    k->pop = (int16_t)imin(k_housing(k), k->pop + gr);
  }
  // keep jobs within the population
  while (k->pop > 0 && k->pop < k->job[0] + k->job[1] + k->job[2] + k->job[3] + k->job[4]) {
    int j = 0;
    for (int i = 1; i < NJOB; i++) if (k->job[i] > k->job[j]) j = i;
    k->job[j]--;
  }
  REPORT("Food %+d Wood %+d\nOre %+d Gold %+d\n", k->stock[R_FOOD] - f0, k->stock[R_WOOD] - w0, k->stock[R_ORE] - o0,
         (int)(k->gold - g0));
  // factions
  for (int i = 0; i < NF; i++) {
    Fac *F = &k->fac[i];
    if (F->flags & F_VASSAL) continue;
    F->str += FD[i].grow / 10 + (rnd(k, 10) < FD[i].grow % 10U ? 1 : 0);
    if (F->cool) F->cool--;
    if (!(F->flags & F_ALLY)) {
      if (F->rel > 0) F->rel--;
      else if (F->rel < 0 && !(F->flags & F_WAR)) F->rel++;
    }
    if ((F->flags & F_ALLY) && F->rel > 35) F->rel -= 3;
    if ((F->flags & F_ALLY) && F->rel < 30) { F->flags &= ~F_ALLY; NOTE("%s ends the alliance!\n", FAC_NAME[i]); }
    if ((F->flags & F_PACT) && F->rel < 0) { F->flags &= ~F_PACT; NOTE("%s cancels the trade pact.\n", FAC_NAME[i]); }
    if (FD[i].aggr >= 40 && !(F->flags & F_ALLY) && k_defense(k) * 10 < F->str * 6) F->rel -= 3;
    F->rel = (int8_t)clampi(F->rel, -100, 100);
  }
  if (rnd(k, 100) < 15 && k_allies(k)) { k->gold += 25; NOTE("Allies send gifts: +25 gold.\n"); }
  if (k->turn >= 6) {
    for (int i = 0; i < NF; i++) {
      Fac *F = &k->fac[i];
      int fl = F->flags;
      if (fl & (F_VASSAL | F_ALLY)) continue;
      if (fl & F_WAR) {
        if (rnd(k, 100) < 70) raid(k, i, true, notes, sizeof(notes));
      } else if (!k->ev && !F->cool &&
                 (F->rel < -20 || (FD[i].aggr >= 60 && k_defense(k) * 10 < F->str * 8 && rnd(k, 100) < 35))) {
        k->ev = EV_ULT; k->ev_a = (uint8_t)i; k->ev_n = 25 + F->str / 2; F->cool = 4;
      }
    }
  }
  if (!k->ev && k->turn >= 2 && rnd(k, 100) < 40) make_event(k);
  k->turn++;
  k->acted = 0;
  for (int i = 0; i < NRES; i++) k->mp[i] = 100;
  // end checks
  if (!k->done) {
    if (k->pop <= 0) k->done = LOSE_DEAD;
    else if (k->mood <= 0) k->done = LOSE_REVOLT;
    else if (k->wonder >= WONDER_STAGES) k->done = WIN_WONDER;
    else if (k_vassals(k) == NF) k->done = WIN_CONQUEST;
    else if (k_allies(k) == NF) k->done = WIN_CONCORD;
    else if (k->gold >= GOLD_WIN) k->done = WIN_GOLD;
    else if (k->turn >= MAX_TURN) k->done = END_TIME;
  }
  k->mood = (int16_t)clampi(k->mood, 0, 100);
  if (k->pop < 0) k->pop = 0;
  if (k->mood < 15 && !k->done) NOTE("The people are close to revolt!\n");
  else if (k->mood < 30 && !k->done) NOTE("Unrest: production -25%%.\n");
  REPORT("Pop %d (%+d)  Mood %d\n%s", k->pop, k->pop - pop0, k->mood, notes);
  if (k->ev && !k->done) {
    EvText et;
    k_event_text(k, &et);
    REPORT("EVENT: %s", et.title);
  }
  return true;
}

void k_end_text(const K *k, char *b, int n) {
  switch (k->done) {
    case WIN_WONDER: snprintf(b, n, "VICTORY!\nThe Grand Cathedral rises. Your name is carved in stone for a thousand years."); break;
    case WIN_CONQUEST: snprintf(b, n, "VICTORY!\nAll three neighbours kneel. Yours is the one true kingdom."); break;
    case WIN_CONCORD: snprintf(b, n, "VICTORY!\nThree allies, one peace. A golden concord of the realms."); break;
    case WIN_GOLD: snprintf(b, n, "VICTORY!\nYour vaults overflow. Kings borrow from YOU now."); break;
    case LOSE_DEAD: snprintf(b, n, "DEFEAT\nYour people have perished. The kingdom is a ghost story."); break;
    case LOSE_REVOLT: snprintf(b, n, "DEFEAT\nThe mob storms the castle. The crown is toppled."); break;
    case LOSE_FALL: snprintf(b, n, "DEFEAT\nEnemy banners fly over your capital. The kingdom has fallen."); break;
    default: snprintf(b, n, "The 20 years are over.\nHistory will judge your reign."); break;
  }
}
