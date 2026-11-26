// Kingdom - game rules. Pure C (no Pebble headers) so the balance bot in tools/sim.c can run on the host.
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define MAX_TURN 80          // seasons; 4 per year
#define NJOB 5
#define NTECH 12
#define NBLD 10
#define NF 3                 // neighbouring factions
#define WONDER_STAGES 6
#define GOLD_WIN 18000
#define WONDER_W 120
#define WONDER_O 120
#define WONDER_G 450
#define B_WONDER NBLD       // pseudo building id: one stage of the Grand Cathedral

enum { J_FARM, J_WOOD, J_MINE, J_GUARD, J_SCHOL };
enum { B_HOUSE, B_STORE, B_MILL, B_SAWMILL, B_SMITHY, B_MARKET, B_LIBRARY, B_BARRACKS, B_WALLS, B_TEMPLE };
enum { T_IRRIG, T_ROT, T_MASONRY, T_METAL, T_ENGIN, T_DRILL, T_STEEL, T_COIN, T_BANK, T_WRITE, T_DIPLO, T_ARCH };
enum { R_FOOD, R_WOOD, R_ORE, R_ARMS, NRES };
enum { F_PACT = 1, F_ALLY = 2, F_WAR = 4, F_VASSAL = 8 };
enum { D_GIFT, D_PACT, D_ALLY, D_TRIBUTE, D_ATTACK, D_PEACE, NDIP };
enum { EV_NONE, EV_PLAGUE, EV_DROUGHT, EV_CARAVAN, EV_SCHOLARS, EV_BANDITS, EV_REFUGEES, EV_FESTIVAL, EV_VEIN,
       EV_PREACHER, EV_ULT, NEV };
// k->done: 0 = playing, 1..9 = victory, 10.. = defeat, 20 = out of time
enum { END_NONE, WIN_WONDER, WIN_CONQUEST, WIN_CONCORD, WIN_GOLD, LOSE_DEAD = 10, LOSE_REVOLT, LOSE_FALL, END_TIME = 20 };

typedef struct {
  int16_t str;
  int8_t rel;
  uint8_t flags;
  uint8_t cool;      // seasons before it may threaten you again
} Fac;

typedef struct {
  uint8_t ver, tax, res_cur, ev, ev_a, acted, warn, done;
  uint16_t turn, techs;
  uint16_t prog[NTECH];
  int16_t pop, mood, kbank, ev_n;
  int16_t job[NJOB];
  int16_t stock[NRES];
  int16_t mp[NRES];          // market price modifiers (%), reset every season
  int32_t gold;
  uint8_t bld[NBLD];
  uint8_t wonder;
  Fac fac[NF];
  uint32_t rng;
} K;

typedef struct {
  int food, wood, ore, ore_used, arms, gold, know, eat, upkeep, tax, trade;
  int mood_target;
} Econ;

typedef struct {
  char title[24], desc[180], a[28], as[44], b[28], bs[44];
} EvText;

typedef struct { const char *name; int w, o, g, max, tech; const char *what; } BldDef;
typedef struct { const char *name; int cost, req; const char *what; } TechDef;

#define SAVE_VER 1
extern const char *const JOB_NAME[NJOB];
extern const char *const RES_NAME[NRES];
extern const char *const TAX_NAME[4];
extern const char *const SEASON_NAME[4];
extern const char *const FAC_NAME[NF];
extern const uint8_t FAC_ALLY_REL[NF];
extern const BldDef BLD[NBLD];
extern const TechDef TECH[NTECH];
extern char k_msg[520];       // result text of the last action
extern char k_report[560];    // season report

void k_new(K *k, uint32_t seed);
bool k_has(const K *k, int tech);
int k_idle(const K *k);
int k_housing(const K *k);
int k_cap(const K *k);
int k_power(const K *k);
int k_defense(const K *k);
int k_score(const K *k);
int k_buildings(const K *k);
int k_allies(const K *k);
int k_vassals(const K *k);
const char *k_rank(int score);
void k_econ(const K *k, Econ *e);
bool k_bld_cost(const K *k, int b, int *w, int *o, int *g);   // false if not unlocked / maxed
bool k_tech_ready(const K *k, int t);
int k_price(const K *k, int res, bool buy);                   // per batch of 10
void k_fac_status(const K *k, int f, char *b, int n);
bool k_dip_label(const K *k, int f, int a, char *title, char *sub);
void k_end_text(const K *k, char *b, int n);
void k_event_text(const K *k, EvText *t);

bool k_set_job(K *k, int job, int n);
bool k_build(K *k, int b);
bool k_research(K *k, int t);
bool k_trade(K *k, int res, bool buy);
bool k_dip(K *k, int f, int a);
bool k_event(K *k, int opt);
bool k_advance(K *k);
