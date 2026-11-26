#!/usr/bin/env python3 -I
"""Balance prototype for Kingdom. Mirrors the rules in src/c/kingdom.c (keep them in sync).
Usage: python3 -I tools/sim.py [persona ...]   (env: SEEDS=n, VERBOSE=1)"""
import os, sys

MAX_TURN = 80
GOLD_WIN = 18000
WONDER_STAGES = 6
J_FARM, J_WOOD, J_MINE, J_GUARD, J_SCHOL = range(5)
(B_HOUSE, B_STORE, B_MILL, B_SAWMILL, B_SMITHY, B_MARKET, B_LIBRARY, B_BARRACKS, B_WALLS, B_TEMPLE) = range(10)
(T_IRRIG, T_ROT, T_MASONRY, T_METAL, T_ENGIN, T_DRILL, T_STEEL, T_COIN, T_BANK, T_WRITE, T_DIPLO, T_ARCH) = range(12)
R_FOOD, R_WOOD, R_ORE, R_ARMS = range(4)
F_PACT, F_ALLY, F_WAR, F_VASSAL = 1, 2, 4, 8
D_GIFT, D_PACT, D_ALLY, D_TRIBUTE, D_ATTACK, D_PEACE = range(6)

# name, wood, ore, gold, max, tech
BLD = [
    ("House", 20, 0, 10, 20, -1), ("Storehouse", 40, 10, 20, 4, T_MASONRY), ("Mill", 30, 10, 25, 4, T_IRRIG),
    ("Sawmill", 20, 15, 25, 4, -1), ("Smithy", 30, 40, 40, 4, T_METAL), ("Market", 40, 10, 60, 3, T_COIN),
    ("Library", 40, 10, 80, 3, T_WRITE), ("Barracks", 40, 30, 60, 3, T_DRILL), ("Walls", 20, 60, 40, 5, T_MASONRY),
    ("Temple", 40, 40, 100, 3, T_WRITE),
]
# name, cost, prereq mask
TECH = [
    ("Irrigation", 40, 0), ("Crop Rotation", 90, 1 << T_IRRIG), ("Masonry", 40, 0), ("Metalworking", 70, 0),
    ("Engineering", 120, (1 << T_MASONRY) | (1 << T_METAL)), ("Drill", 50, 0),
    ("Steel", 110, (1 << T_DRILL) | (1 << T_METAL)), ("Coinage", 50, 0), ("Banking", 100, 1 << T_COIN),
    ("Writing", 45, 0), ("Diplomacy", 90, 1 << T_WRITE), ("Architecture", 250, (1 << T_MASONRY) | (1 << T_WRITE)),
]
FOOD_SEASON = [100, 130, 160, 10]
TAXR = [50, 100, 150, 220]
TAXMOOD = [12, 0, -12, -30]
# str0, rel0, aggression, growth (tenths/season), trade value
FAC = [("Northmark", 34, -10, 70, 40, 6, 88), ("Sunhaven", 26, 15, 20, 30, 10, 65), ("Ironhold", 38, 0, 45, 35, 8, 76)]
BASE_PRICE = [12, 18, 25, 60]   # per 10 units
PRICE_FOOD = [100, 80, 60, 200]
PRICE_WOOD = [100, 100, 100, 130]


class K:
    pass


def new(seed):
    k = K()
    k.rng = (seed * 2654435761 + 12345) % (1 << 32) or 1
    k.turn = 0; k.tax = 1; k.res_cur = -1; k.techs = 0; k.prog = [0] * 12
    k.pop = 26; k.job = [10, 6, 4, 4, 0]; k.gold = 120
    k.stock = [100, 60, 30, 0]; k.mood = 60; k.kbank = 0
    k.bld = [0] * 10; k.wonder = 0
    k.fac = [dict(str=f[1], rel=f[2], flags=0, cool=0) for f in FAC]
    k.ev = 0; k.ev_a = 0; k.ev_n = 0; k.acted = 0; k.warn = 0; k.done = 0
    k.mp = [100] * 4
    k.log = []
    return k


def rnd(k, n):
    k.rng = (k.rng * 1664525 + 1013904223) % (1 << 32)
    return (k.rng >> 16) % n


def has(k, t): return bool(k.techs >> t & 1)
def idle(k): return k.pop - sum(k.job)
def housing(k): return 30 + (8 + (4 if has(k, T_ENGIN) else 0)) * k.bld[B_HOUSE]
def cap(k): return 150 + 100 * k.bld[B_STORE]


def power(k):
    g = k.job[J_GUARD]
    armed = min(k.stock[R_ARMS], g)
    return (g + armed) * (100 + 40 * k.bld[B_BARRACKS] + (25 if has(k, T_STEEL) else 0)) // 100


def allies(k): return sum(1 for f in k.fac if f["flags"] & F_ALLY)
def vassals(k): return sum(1 for f in k.fac if f["flags"] & F_VASSAL)


def defense(k):
    return power(k) + 12 * k.bld[B_WALLS] * (3 if has(k, T_ENGIN) else 2) // 2 + sum(f["str"] // 5 for f in k.fac if f["flags"] & F_ALLY)


def econ(k):
    s = k.turn & 3
    mp = 75 if k.mood < 30 else (110 if k.mood >= 75 else 100)
    e = {}
    fm = 100 + (20 if has(k, T_IRRIG) else 0) + (25 if has(k, T_ROT) else 0) + 12 * k.bld[B_MILL]
    e["food"] = k.job[J_FARM] * 4 * FOOD_SEASON[s] * fm * mp // 1000000
    e["wood"] = k.job[J_WOOD] * 4 * (70 if s == 3 else 100) * (100 + 15 * k.bld[B_SAWMILL]) * mp // 1000000
    e["ore"] = k.job[J_MINE] * 3 * (125 if has(k, T_ENGIN) else 100) * mp // 10000
    smith = k.bld[B_SMITHY]
    n = min(smith, (k.stock[R_ORE] + e["ore"]) // 3)
    e["ore_used"] = n * 3
    e["arms"] = n * (3 if has(k, T_STEEL) else 2)
    e["know"] = k.job[J_SCHOL] * 2 * (100 + 30 * k.bld[B_LIBRARY]) // 100
    e["eat"] = k.pop
    mk = 100 + 10 * k.bld[B_MARKET] + (25 if has(k, T_BANK) else 0)
    e["tax"] = k.pop * TAXR[k.tax] * mk // 10000
    trade = 0
    for i, f in enumerate(k.fac):
        if f["flags"] & F_VASSAL: trade += 5 + FAC[i][5]
        elif f["flags"] & F_PACT and not f["flags"] & F_WAR: trade += FAC[i][5] * (100 + 10 * k.bld[B_MARKET]) // 100
    e["trade"] = trade
    e["upkeep"] = k.job[J_GUARD] // 2
    e["gold"] = e["tax"] + trade - e["upkeep"]
    tgt = 55 + TAXMOOD[k.tax] + 8 * k.bld[B_TEMPLE]
    if idle(k) * 4 > k.pop: tgt -= 6
    if any(f["flags"] & F_WAR and not f["flags"] & F_VASSAL for f in k.fac): tgt -= 5
    e["mood_target"] = tgt
    return e


def bld_cost(k, b):
    d = BLD[b]
    if d[5] >= 0 and not has(k, d[5]): return None
    if k.bld[b] >= d[4]: return None
    m = 100 + 25 * k.bld[b]
    return d[1] * m // 100, d[2] * m // 100, d[3] * m // 100


def tech_ready(k, t):
    return not has(k, t) and (k.techs & TECH[t][2]) == TECH[t][2]


def score(k):
    return (k.pop * 3 + max(0, k.gold) // 5 + bin(k.techs).count("1") * 30 + sum(k.bld) * 8 + vassals(k) * 200
            + allies(k) * 80 + k.wonder * 50 + (1000 if 0 < k.done < 10 else 0))


# ------------------------------------------------------------------ actions
def set_job(k, job, n):
    cur = k.job[job]
    n = max(0, min(n, cur + idle(k)))
    k.job[job] = n
    return True


def build(k, b):
    c = bld_cost(k, b)
    if not c: return False
    w, o, g = c
    if k.stock[R_WOOD] < w or k.stock[R_ORE] < o or k.gold < g: return False
    k.stock[R_WOOD] -= w; k.stock[R_ORE] -= o; k.gold -= g; k.bld[b] += 1
    return True


def build_wonder(k):
    if not has(k, T_ARCH) or k.wonder >= WONDER_STAGES: return False
    if k.stock[R_WOOD] < 120 or k.stock[R_ORE] < 120 or k.gold < 450: return False
    k.stock[R_WOOD] -= 120; k.stock[R_ORE] -= 120; k.gold -= 450; k.wonder += 1
    return True


def research(k, t):
    if not tech_ready(k, t): return False
    k.res_cur = t
    return True


def price(k, res, buy):
    s = k.turn & 3
    p = BASE_PRICE[res]
    if res == R_FOOD: p = p * PRICE_FOOD[s] // 100
    if res == R_WOOD: p = p * PRICE_WOOD[s] // 100
    p = p * k.mp[res] // 100
    pacts = sum(1 for f in k.fac if f["flags"] & (F_PACT | F_ALLY) and not f["flags"] & F_WAR)
    if buy: return p * (100 - 4 * pacts) // 100
    return p * (60 + 5 * pacts) // 100


def trade(k, res, buy):
    p = price(k, res, buy)
    if buy:
        if k.gold < p or k.stock[res] + 10 > (200 if res == R_ARMS else cap(k)): return False
        k.gold -= p; k.stock[res] += 10; k.mp[res] = min(250, k.mp[res] + 8)
    else:
        if k.stock[res] < 10: return False
        k.gold += p; k.stock[res] -= 10; k.mp[res] = max(40, k.mp[res] - 8)
    return True


def dip(k, f, a):
    F = k.fac[f]; fl = F["flags"]
    if fl & F_VASSAL: return False
    if a == D_GIFT:
        if k.gold < 50: return False
        k.gold -= 50; F["rel"] = min(100, F["rel"] + max(2, 10 - F["rel"] // 10))
        if fl & F_WAR and F["rel"] > 10: pass
    elif a == D_PACT:
        if fl & (F_PACT | F_WAR) or F["rel"] < 10 or k.gold < 40: return False
        k.gold -= 40; F["flags"] |= F_PACT
    elif a == D_ALLY:
        if not has(k, T_DIPLO) or not fl & F_PACT or fl & (F_ALLY | F_WAR) or F["rel"] < FAC[f][6] or k.gold < 250: return False
        k.gold -= 250; F["flags"] |= F_ALLY
    elif a == D_TRIBUTE:
        if fl & F_ALLY or power(k) * 100 < F["str"] * 120 or k.acted: return False
        k.gold += 30 + F["str"] // 2; F["rel"] -= 25; k.acted = 1
        F["flags"] &= ~F_PACT
        if F["rel"] < -30: F["flags"] |= F_WAR
    elif a == D_ATTACK:
        return attack(k, f)
    elif a == D_PEACE:
        c = 30 + F["str"] // 2
        if not fl & F_WAR or k.gold < c: return False
        k.gold -= c; F["flags"] &= ~F_WAR; F["rel"] = max(F["rel"], -5)
    return True


def attack(k, f):
    F = k.fac[f]
    g = k.job[J_GUARD]
    if k.acted or g < 1: return False
    k.acted = 1
    if F["flags"] & F_ALLY: F["rel"] -= 40; k.mood -= 5
    F["flags"] &= ~(F_PACT | F_ALLY); F["flags"] |= F_WAR; F["rel"] = max(-100, F["rel"] - 30)
    mine = power(k) * (80 + rnd(k, 41)) // 100
    theirs = F["str"] * (80 + rnd(k, 41)) // 100
    lost = max(1, g * (15 if mine > theirs else 30) // 100)
    k.stock[R_ARMS] = max(0, k.stock[R_ARMS] - g // 4)
    k.pop -= lost; k.job[J_GUARD] -= lost
    if mine > theirs:
        F["str"] -= mine // 4 + 2
        k.gold += 20 + max(0, F["str"]) // 2
        if F["str"] <= 0:
            F["str"] = 0; F["flags"] = F_VASSAL
        return True
    k.mood -= 5
    return True


# ------------------------------------------------------------------ events
def make_event(k):
    W = {1: 10, 2: 10, 3: 10, 4: 8, 5: 10, 6: 0, 7: 8, 8: 8, 9: 8}   # 4 scholars, 5 bandits (same ids as C)
    if k.pop < housing(k) - 4: W[6] = 10
    if k.pop < 20: W[1] = 0
    r = rnd(k, sum(W.values()))
    ev = 1
    while ev < 10:
        if r < W[ev]: break
        r -= W[ev]
        ev += 1
    k.ev = ev; k.ev_a = 0
    k.ev_n = {1: 40 + k.pop // 2, 2: 30 + k.pop // 2, 3: 50, 4: 40, 5: 35, 7: 40, 8: 30, 9: 50}.get(ev, 0)
    if ev == 6: k.ev_n = 6 + rnd(k, 8)
    if ev == 3: k.ev_a = rnd(k, 3)


def event(k, opt):
    ev, n = k.ev, k.ev_n
    if ev == 1:
        if opt == 0:
            if k.gold < n: return False
            k.gold -= n; k.mood += 2
        else:
            k.pop -= k.pop * 12 // 100 + 1; k.mood -= 5
    elif ev == 2:
        if opt == 0:
            if k.gold < n: return False
            k.gold -= n; k.stock[R_FOOD] += 40
        else:
            k.stock[R_FOOD] -= k.stock[R_FOOD] * 30 // 100; k.mood -= 3
    elif ev == 3:
        if opt == 0:
            if k.gold < n: return False
            k.gold -= n; k.stock[(R_ORE, R_WOOD, R_FOOD)[k.ev_a]] += (40, 45, 60)[k.ev_a]
    elif ev == 4:
        if opt == 0:
            if k.gold < n: return False
            k.gold -= n; k.kbank += 35 + 10 * k.bld[B_LIBRARY]
    elif ev == 5:
        if opt == 0:
            if k.gold < n: return False
            k.gold -= n
        elif power(k) * (80 + rnd(k, 41)) // 100 >= 20 + k.turn // 2:
            k.gold += 20
        else:
            k.job[J_GUARD] = max(0, k.job[J_GUARD] - 2); k.pop -= 2; k.gold = max(0, k.gold - 25)
    elif ev == 6:
        if opt == 0:
            m = min(n, max(0, housing(k) - k.pop))
            k.pop += m; k.stock[R_FOOD] = max(0, k.stock[R_FOOD] - n * 2); k.mood += 2
        else: k.mood -= 3
    elif ev == 7:
        if opt == 0:
            if k.gold < n: return False
            k.gold -= n; k.stock[R_FOOD] = max(0, k.stock[R_FOOD] - 20); k.mood += 15
        else: k.mood -= 6
    elif ev == 8:
        if opt == 0:
            if k.gold < n: return False
            k.gold -= n; k.stock[R_ORE] += 70
        else: k.stock[R_ORE] += 25
    elif ev == 9:
        if opt == 0: k.mood -= 5
        else:
            if k.gold < n: return False
            k.gold -= n; k.mood += 10
    elif ev == 10:
        F = k.fac[k.ev_a]
        if opt == 0:
            k.gold -= min(k.gold, n); F["rel"] = min(100, F["rel"] + 8)
        else:
            F["rel"] -= 10
            if F["rel"] < -30: F["flags"] |= F_WAR
            raid(k, k.ev_a, False)
    k.mood = max(0, min(100, k.mood))
    k.ev = 0
    return True


def raid(k, f, war):
    F = k.fac[f]
    d = defense(k) * (80 + rnd(k, 41)) // 100
    a = F["str"] * (80 + rnd(k, 41)) // 100
    if d >= a:
        F["str"] = max(1, F["str"] - 6)
        return "repelled"
    k.gold -= k.gold // 4
    k.stock[R_FOOD] -= k.stock[R_FOOD] // 4
    k.stock[R_ORE] -= k.stock[R_ORE] // 5
    k.pop -= k.pop * 5 // 100 + 1
    k.mood -= 6
    if war and defense(k) * 4 < F["str"] and rnd(k, 100) < 35:
        k.done = 12
    return "raided"


# ------------------------------------------------------------------ season
def advance(k):
    if k.ev or k.done: return False
    e = econ(k)
    s = k.turn & 3
    # disasters
    r = rnd(k, 100)
    if k.turn > 1:
        if r < 6: k.stock[R_WOOD] = k.stock[R_WOOD] * 65 // 100
        elif r < 12: k.stock[R_FOOD] = k.stock[R_FOOD] * 70 // 100
        elif r < 17: e["food"] += 40
        elif r < 20: k.pop -= k.pop // 12
    k.stock[R_FOOD] += e["food"] - e["eat"]
    k.stock[R_WOOD] += e["wood"]
    k.stock[R_ORE] += e["ore"] - e["ore_used"]
    k.stock[R_ARMS] = k.stock[R_ARMS] * 90 // 100 + e["arms"]
    starve = 0
    if k.stock[R_FOOD] < 0:
        starve = (-k.stock[R_FOOD]) // 2 + 1
        k.stock[R_FOOD] = 0
        k.pop -= starve
        k.mood -= 8
    for i in (0, 1, 2): k.stock[i] = min(k.stock[i], cap(k))
    k.stock[R_ARMS] = min(k.stock[R_ARMS], 200)
    k.gold += e["gold"]
    if k.gold < 0:
        k.gold = 0; k.job[J_GUARD] = max(0, k.job[J_GUARD] - 2); k.mood -= 3
    # research
    k.kbank += e["know"]
    t = k.res_cur
    if t >= 0 and tech_ready(k, t):
        k.prog[t] += k.kbank; k.kbank = 0
        if k.prog[t] >= TECH[t][1]:
            k.kbank = k.prog[t] - TECH[t][1]; k.prog[t] = TECH[t][1]
            k.techs |= 1 << t; k.res_cur = -1
    # mood
    d = e["mood_target"] - k.mood
    k.mood += d // 3 if abs(d) >= 3 else (1 if d > 0 else -1 if d < 0 else 0)
    # growth
    if starve == 0 and k.pop < housing(k):
        g = max(1, k.pop * (8 if k.mood >= 50 else 4) // 100)
        k.pop = min(housing(k), k.pop + g)
    # jobs fit pop
    while k.pop > 0 and k.pop < sum(k.job):
        j = max(range(5), key=lambda i: k.job[i])
        k.job[j] -= 1
    # factions
    for i, F in enumerate(k.fac):
        name, s0, r0, aggr, grow, tv, _ = FAC[i]
        if F["flags"] & F_VASSAL: continue
        F["str"] += grow // 10 + (1 if rnd(k, 10) < grow % 10 else 0)
        if F["cool"]: F["cool"] -= 1
        if not F["flags"] & F_ALLY:
            if F["rel"] > 0: F["rel"] -= 1
            elif F["rel"] < 0 and not (F["flags"] & F_WAR): F["rel"] += 1
        if F["flags"] & F_ALLY and F["rel"] < 30: F["flags"] &= ~F_ALLY
        if F["flags"] & F_ALLY and F["rel"] > 35: F["rel"] -= 3   # friendship needs upkeep
        if F["flags"] & F_PACT and F["rel"] < 0: F["flags"] &= ~F_PACT
        if aggr >= 40 and not F["flags"] & F_ALLY and defense(k) * 10 < F["str"] * 6: F["rel"] -= 3
        F["rel"] = max(-100, min(100, F["rel"]))
    if rnd(k, 100) < 15 and allies(k):
        k.gold += 25
    # hostile acts (only one ultimatum per season; war raids always)
    if k.turn >= 6:
        for i, F in enumerate(k.fac):
            fl = F["flags"]
            if fl & (F_VASSAL | F_ALLY): continue
            if fl & F_WAR:
                if rnd(k, 100) < 70: raid(k, i, True)
            elif not k.ev and not F["cool"] and (F["rel"] < -20 or (FAC[i][3] >= 60 and defense(k) * 10 < F["str"] * 8 and rnd(k, 100) < 35)):
                k.ev = 10; k.ev_a = i; k.ev_n = 25 + F["str"] // 2; F["cool"] = 4
    if not k.ev and k.turn >= 2 and rnd(k, 100) < 40: make_event(k)
    k.turn += 1
    k.acted = 0
    k.mp = [100] * 4
    # end checks
    if k.done == 0:
        if k.pop <= 0: k.done = 10
        elif k.mood <= 0: k.done = 11
        elif k.wonder >= WONDER_STAGES: k.done = 1
        elif vassals(k) == 3: k.done = 2
        elif allies(k) == 3: k.done = 3
        elif k.gold >= GOLD_WIN: k.done = 4
        elif k.turn >= MAX_TURN: k.done = 20
    k.mood = max(0, min(100, k.mood))
    if k.pop < 0: k.pop = 0
    return True


# ------------------------------------------------------------------ bots
def best_pick(k, want):
    for t in want:
        if tech_ready(k, t): return t
    return -1


class Bot:
    def __init__(self, name, guards, schol, order, tech, war=False, dipl=False, wonder=False, tax=1, gold_hoard=False):
        self.__dict__.update(locals())


PERSONAS = {
    "wonder": Bot("wonder", 0.2, 0.2, [B_HOUSE, B_STORE, B_WALLS, B_LIBRARY, B_SAWMILL, B_WALLS, B_BARRACKS, B_MILL, B_WALLS, B_TEMPLE, B_MARKET, B_HOUSE],
                  [T_MASONRY, T_WRITE, T_DRILL, T_ARCH, T_IRRIG, T_COIN, T_METAL, T_ROT], wonder=True),
    "warlord": Bot("warlord", 0.32, 0.08, [B_HOUSE, B_STORE, B_SMITHY, B_BARRACKS, B_HOUSE, B_WALLS, B_SMITHY, B_BARRACKS, B_TEMPLE],
                   [T_MASONRY, T_METAL, T_DRILL, T_STEEL, T_IRRIG, T_WRITE], war=True),
    "diplomat": Bot("diplomat", 0.14, 0.18, [B_HOUSE, B_MARKET, B_STORE, B_TEMPLE, B_HOUSE, B_WALLS, B_LIBRARY],
                    [T_COIN, T_WRITE, T_DIPLO, T_MASONRY, T_IRRIG], dipl=True),
    "tycoon": Bot("tycoon", 0.14, 0.12, [B_HOUSE, B_MARKET, B_STORE, B_HOUSE, B_MARKET, B_TEMPLE, B_MARKET, B_WALLS, B_BARRACKS],
                  [T_COIN, T_BANK, T_MASONRY, T_IRRIG, T_WRITE, T_DRILL], tax=2, gold_hoard=True),
    "idle": Bot("idle", 0.0, 0.0, [], []),
}


def alloc(k, bot):
    pop = k.pop
    for j in range(5): k.job[j] = 0
    fm = 100 + (20 if has(k, T_IRRIG) else 0) + (25 if has(k, T_ROT) else 0) + 12 * k.bld[B_MILL]
    farm = int(pop * 100 / (4 * fm / 100.0 * 1.0) / 100 * 1.15) + 1   # feed everyone
    k.job[J_FARM] = min(pop, farm)
    k.job[J_GUARD] = min(idle(k), int(pop * bot.guards))
    k.job[J_SCHOL] = min(idle(k), int(pop * bot.schol)) if bot.tech else 0
    left = idle(k)
    ore_share = 0.5 if (bot.war or k.bld[B_SMITHY]) else 0.4
    ore_n = int(left * (1 - 0.6)) if not bot.war else int(left * 0.5)
    k.job[J_MINE] = ore_n
    k.job[J_WOOD] = left - ore_n if not (bot.name == "idle") else 0


def pick_event(k, bot):
    ev = k.ev
    if ev == 10:
        n = k.ev_n
        return 0 if (k.gold >= n and defense(k) * 100 < k.fac[k.ev_a]["str"] * (110 if bot.war or bot.dipl else 400)) else 1
    if ev in (1, 2, 3, 4, 7, 8): return 0 if k.gold > 120 + k.ev_n else 1
    if ev == 5: return 1 if power(k) > 30 + k.turn // 2 else 0
    if ev == 6: return 0
    if ev == 9: return 1 if k.gold > 200 else 0
    return 0


def play(seed, bot, verbose=False):
    k = new(seed)
    k.tax = bot.tax
    while not k.done:
        if k.ev:
            opt = pick_event(k, bot)
            if not event(k, opt) and not event(k, 1 - opt if k.ev else 0): k.ev = 0
        alloc(k, bot)
        # research
        if bot.tech and (k.res_cur < 0 or not tech_ready(k, k.res_cur)):
            t = best_pick(k, bot.tech)
            if t < 0:
                for t2 in range(12):
                    if tech_ready(k, t2): t = t2; break
            if t >= 0: research(k, t)
        # wonder
        if bot.wonder:
            while build_wonder(k): pass
        # build
        for _ in range(3):
            for b in bot.order:
                if b == B_HOUSE and housing(k) > k.pop + 10: continue
                if bld_cost(k, b) and build(k, b): break
        # trade surplus
        if k.bld[B_MARKET]:
            for _ in range(3):
                if k.stock[R_ORE] > cap(k) * 0.8: trade(k, R_ORE, False)
                if k.stock[R_WOOD] > cap(k) * 0.8: trade(k, R_WOOD, False)
                if k.stock[R_FOOD] < k.pop * 0.7 and (k.turn & 3) != 2: trade(k, R_FOOD, True)
        # diplomacy
        for f in range(3):
            F = k.fac[f]
            if F["flags"] & F_VASSAL: continue
            if bot.dipl:
                if not F["flags"] & F_PACT and F["rel"] < 10 and k.gold > 150: dip(k, f, D_GIFT)
                if F["rel"] >= 10: dip(k, f, D_PACT)
                if F["rel"] < FAC[f][6] + 5 and F["flags"] & F_PACT and k.gold > 200: dip(k, f, D_GIFT)
                dip(k, f, D_ALLY)
            else:
                if F["rel"] < 10 and k.gold > 220 and bot.name != "warlord": dip(k, f, D_GIFT)
                if F["rel"] >= 10 and bot.name != "warlord": dip(k, f, D_PACT)
            if F["flags"] & F_WAR and not bot.war and k.gold >= 30 + F["str"] // 2 and k.gold > 100: dip(k, f, D_PEACE)
        if bot.war and not k.acted:
            tgts = sorted((f for f in range(3) if not k.fac[f]["flags"] & F_VASSAL), key=lambda f: k.fac[f]["str"])
            for f in tgts:
                if power(k) * 100 > k.fac[f]["str"] * 115:
                    dip(k, f, D_ATTACK); break
        if verbose: print(k.turn, k.pop, k.mood, [int(x) for x in k.stock], k.gold, k.job, power(k), defense(k), [(f["str"], f["rel"], f["flags"]) for f in k.fac])
        advance(k)
    return k


PARITY_ORDER = [B_HOUSE, B_SAWMILL, B_HOUSE, B_STORE, B_MILL, B_WALLS, B_LIBRARY, B_MARKET, B_BARRACKS, B_SMITHY, B_TEMPLE]


def parity(seed, turns):
    """Fixed policy, also coded in main.c under KINGDOM_DEBUG; compare the per-season log lines."""
    k = new(seed)
    out = []
    for _ in range(turns):
        if k.done: break
        if k.ev:
            if not event(k, 0 if k.ev == 10 else 1): event(k, 0)
            k.ev = 0
        half = idle(k) // 2
        set_job(k, J_FARM, k.job[J_FARM] + half)
        set_job(k, J_SCHOL, k.job[J_SCHOL] + idle(k) // 2)
        set_job(k, J_WOOD, k.job[J_WOOD] + idle(k))
        if k.res_cur < 0:
            for t in range(12):
                if tech_ready(k, t): research(k, t); break
        for b in PARITY_ORDER:
            if bld_cost(k, b) and build(k, b): break
        for f in range(3):
            F = k.fac[f]
            if F["flags"] & F_VASSAL: continue
            if F["rel"] < 10 and k.gold > 200: dip(k, f, D_GIFT)
            elif F["rel"] >= 10: dip(k, f, D_PACT)
            dip(k, f, D_ALLY)
        advance(k)
        out.append("T%d pop%d mood%d g%d f%d w%d o%d a%d s%d,%d,%d r%d,%d,%d tc%d b%d ev%d d%d" % (
            k.turn, k.pop, k.mood, k.gold, *k.stock, *[f["str"] for f in k.fac], *[f["rel"] for f in k.fac],
            bin(k.techs).count("1"), sum(k.bld), k.ev, k.done))
    return out


NAMES = {1: "WONDER", 2: "CONQUEST", 3: "CONCORD", 4: "GOLD", 10: "dead", 11: "revolt", 12: "fell", 20: "time"}

if __name__ == "__main__":
    if sys.argv[1:2] == ["parity"]:
        print("\n".join(parity(777, 40)))
        sys.exit()
    names = sys.argv[1:] or list(PERSONAS)
    seeds = int(os.environ.get("SEEDS", "40"))
    for n in names:
        res = {}
        sc = []; turns = []; wins = []
        for s in range(1, seeds + 1):
            k = play(s, PERSONAS[n], bool(os.environ.get("VERBOSE")))
            res[NAMES[k.done]] = res.get(NAMES[k.done], 0) + 1
            sc.append(score(k)); turns.append(k.turn)
            if 0 < k.done < 10: wins.append(k.turn)
        print("%-9s avg score %5d  win turn %4.1f  %s" % (n, sum(sc) // len(sc), sum(wins) / max(1, len(wins)), res))
