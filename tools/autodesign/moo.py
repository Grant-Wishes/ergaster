"""Constrained multi-objective optimisation (NSGA-II) and Pareto utilities, standard library only.

All objectives are minimised. A design is *feasible* when its total constraint violation
``cv`` is zero. Deb's constrained-domination rule is used, so an infeasible design never
displaces a feasible one and infeasible designs are ordered by how little they violate.
"""
import math
import random


class Ind:
    __slots__ = ("x", "f", "cv", "rank", "crowd", "info")

    def __init__(self, x, f=None, cv=0.0, info=None):
        self.x, self.f, self.cv, self.info = list(x), f, cv, info
        self.rank, self.crowd = 0, 0.0


def dominates(a, b):
    """Constrained domination: does ``a`` dominate ``b``?"""
    if a.cv == 0 and b.cv > 0:
        return True
    if a.cv > 0 and b.cv == 0:
        return False
    if a.cv > 0 and b.cv > 0:
        return a.cv < b.cv
    better = False
    for fa, fb in zip(a.f, b.f):
        if fa > fb:
            return False
        if fa < fb:
            better = True
    return better


def nondominated_sort(pop):
    n = len(pop)
    dominated_by = [[] for _ in range(n)]
    count = [0] * n
    fronts = [[]]
    for i in range(n):
        for j in range(i + 1, n):
            if dominates(pop[i], pop[j]):
                dominated_by[i].append(j)
                count[j] += 1
            elif dominates(pop[j], pop[i]):
                dominated_by[j].append(i)
                count[i] += 1
    for i in range(n):
        if count[i] == 0:
            pop[i].rank = 0
            fronts[0].append(i)
    k = 0
    while fronts[k]:
        nxt = []
        for i in fronts[k]:
            for j in dominated_by[i]:
                count[j] -= 1
                if count[j] == 0:
                    pop[j].rank = k + 1
                    nxt.append(j)
        k += 1
        fronts.append(nxt)
    return [[pop[i] for i in front] for front in fronts if front]


def assign_crowding(front):
    for ind in front:
        ind.crowd = 0.0
    if len(front) <= 2:
        for ind in front:
            ind.crowd = math.inf
        return
    for m in range(len(front[0].f)):
        order = sorted(front, key=lambda i: i.f[m])
        order[0].crowd = order[-1].crowd = math.inf
        span = order[-1].f[m] - order[0].f[m]
        if span <= 0:
            continue
        for k in range(1, len(order) - 1):
            order[k].crowd += (order[k + 1].f[m] - order[k - 1].f[m]) / span


def crowded_less(a, b):
    return a.rank < b.rank or (a.rank == b.rank and a.crowd > b.crowd)


def latin_hypercube(n, bounds, rng):
    dims = len(bounds)
    cols = []
    for _ in range(dims):
        perm = list(range(n))
        rng.shuffle(perm)
        cols.append([(p + rng.random()) / n for p in perm])
    return [[lo + cols[d][i] * (hi - lo) for d, (lo, hi) in enumerate(bounds)] for i in range(n)]


def sbx(a, b, bounds, rng, eta=15.0, pc=0.9):
    c1, c2 = list(a), list(b)
    if rng.random() > pc:
        return c1, c2
    for i, (lo, hi) in enumerate(bounds):
        if rng.random() > 0.5 or abs(a[i] - b[i]) < 1e-12:
            continue
        x1, x2 = sorted((a[i], b[i]))
        u = rng.random()
        beta = 1.0 + 2.0 * min(x1 - lo, hi - x2) / (x2 - x1)
        alpha = 2.0 - beta ** -(eta + 1)
        bq = (u * alpha) ** (1 / (eta + 1)) if u <= 1 / alpha else (1 / (2 - u * alpha)) ** (1 / (eta + 1))
        v1 = 0.5 * ((x1 + x2) - bq * (x2 - x1))
        v2 = 0.5 * ((x1 + x2) + bq * (x2 - x1))
        c1[i], c2[i] = min(max(v1, lo), hi), min(max(v2, lo), hi)
        if rng.random() < 0.5:
            c1[i], c2[i] = c2[i], c1[i]
    return c1, c2


def poly_mutate(x, bounds, rng, eta=20.0, pm=None):
    pm = pm if pm is not None else 1.0 / len(x)
    y = list(x)
    for i, (lo, hi) in enumerate(bounds):
        if rng.random() > pm:
            continue
        d1, d2 = (y[i] - lo) / (hi - lo), (hi - y[i]) / (hi - lo)
        u = rng.random()
        if u < 0.5:
            dq = (2 * u + (1 - 2 * u) * (1 - d1) ** (eta + 1)) ** (1 / (eta + 1)) - 1
        else:
            dq = 1 - (2 * (1 - u) + 2 * (u - 0.5) * (1 - d2) ** (eta + 1)) ** (1 / (eta + 1))
        y[i] = min(max(y[i] + dq * (hi - lo), lo), hi)
    return y


def hypervolume_2d(points, ref):
    """Dominated hypervolume of 2-objective minimisation points w.r.t. a reference point."""
    pts = sorted((p for p in points if p[0] < ref[0] and p[1] < ref[1]))
    volume, best = 0.0, ref[1]
    for x, y in pts:
        if y < best:
            volume += (ref[0] - x) * (best - y)
            best = y
    return volume


def pareto_front(inds):
    feasible = [i for i in inds if i.cv == 0 and (not i.info or i.info.get("numerically_valid", True))]
    return [a for a in feasible if not any(dominates(b, a) for b in feasible if b is not a)]


def nsga2(evaluate_batch, bounds, pop_size, generations, rng, seeds=(), on_generation=None):
    """Run NSGA-II. ``evaluate_batch(list of x) -> list of (objectives, cv, info)``.

    Returns (final population, archive of every evaluated individual).
    """
    def make(xs):
        return [Ind(x, f, cv, info) for x, (f, cv, info) in zip(xs, evaluate_batch(xs))]

    start = [list(s) for s in seeds][:pop_size]
    start += latin_hypercube(pop_size - len(start), bounds, rng)
    evaluated = make(start)
    archive = list(evaluated)
    pop = [i for i in evaluated if not i.info or i.info.get("numerically_valid", True)]
    if len(pop) < 2:
        raise RuntimeError("Too few numerically valid candidates; solver failures are not physical constraint violations")
    fronts = nondominated_sort(pop)
    for fr in fronts:
        assign_crowding(fr)
    if on_generation:
        on_generation(0, pop, archive)
    for gen in range(1, generations + 1):
        children_x = []
        while len(children_x) < pop_size:
            p = [min(rng.sample(pop, 2), key=lambda i: (i.rank, -i.crowd)) for _ in range(2)]
            c1, c2 = sbx(p[0].x, p[1].x, bounds, rng)
            children_x += [poly_mutate(c1, bounds, rng), poly_mutate(c2, bounds, rng)]
        children = make(children_x[:pop_size])
        archive += children
        union = pop + [i for i in children if not i.info or i.info.get("numerically_valid", True)]
        fronts = nondominated_sort(union)
        pop = []
        for fr in fronts:
            assign_crowding(fr)
            if len(pop) + len(fr) <= pop_size:
                pop += fr
            else:
                pop += sorted(fr, key=lambda i: -i.crowd)[:pop_size - len(pop)]
                break
        if on_generation:
            on_generation(gen, pop, archive)
    return pop, archive
