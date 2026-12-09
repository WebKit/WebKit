#!/usr/bin/env python3
"""Welch's t-test and confidence intervals for the GC DOM measurement scripts (no numpy/scipy).

welch(a, b, alpha=0.05) -> (delta = mean(b) - mean(a), ci_lo, ci_hi, p, df)
describe(a, b, higher_is_better) -> a one-line summary with the delta in % of mean(a) and its CI.
"""
import math
import statistics as st

# Student t distribution via the regularized incomplete beta function (Numerical Recipes betacf).
def betacf(a, b, x):
    qab, qap, qam = a + b, a + 1, a - 1
    c, d = 1.0, 1.0 - qab * x / qap
    d = 1.0 / (d if abs(d) > 1e-300 else 1e-300); h = d
    for m in range(1, 300):
        m2 = 2 * m
        aa = m * (b - m) * x / ((qam + m2) * (a + m2))
        d = 1 + aa * d; d = 1 / (d if abs(d) > 1e-300 else 1e-300)
        c = 1 + aa / c if abs(c) > 1e-300 else 1e300
        h *= d * c
        aa = -(a + m) * (qab + m) * x / ((a + m2) * (qap + m2))
        d = 1 + aa * d; d = 1 / (d if abs(d) > 1e-300 else 1e-300)
        c = 1 + aa / c if abs(c) > 1e-300 else 1e300
        de = d * c; h *= de
        if abs(de - 1) < 1e-12:
            break
    return h

def betai(a, b, x):
    if x <= 0: return 0.0
    if x >= 1: return 1.0
    bt = math.exp(math.lgamma(a + b) - math.lgamma(a) - math.lgamma(b) + a * math.log(x) + b * math.log(1 - x))
    return bt * betacf(a, b, x) / a if x < (a + 1) / (a + b + 2) else 1 - bt * betacf(b, a, 1 - x) / b

def t_two_sided_p(t, df):
    return betai(df / 2, 0.5, df / (df + t * t))

def t_crit(df, alpha=0.05):
    lo, hi = 0.0, 100.0
    for _ in range(200):
        mid = (lo + hi) / 2
        if t_two_sided_p(mid, df) > alpha: lo = mid
        else: hi = mid
    return (lo + hi) / 2

def welch(a, b, alpha=0.05):
    """Needs at least two samples per side."""
    if len(a) < 2 or len(b) < 2:
        raise ValueError('Welch needs at least 2 samples per side (got %d and %d)' % (len(a), len(b)))
    ma, mb = st.mean(a), st.mean(b)
    va, vb = st.variance(a), st.variance(b)
    na, nb = len(a), len(b)
    se2 = va / na + vb / nb
    se = math.sqrt(se2)
    df = se2 ** 2 / ((va / na) ** 2 / (na - 1) + (vb / nb) ** 2 / (nb - 1)) if se2 > 0 else na + nb - 2
    d = mb - ma
    tc = t_crit(df, alpha)
    p = t_two_sided_p(abs(d) / se, df) if se > 0 else (1.0 if d == 0 else 0.0)
    return d, d - tc * se, d + tc * se, p, df


def significance(p):
    return '***' if p < 0.001 else '**' if p < 0.01 else '*' if p < 0.05 else ''


def holm(pvalues, alpha=0.05):
    """[(p, name)] -> names that are significant after Holm-Bonferroni correction."""
    ordered = sorted(pvalues)
    result = []
    for i, (p, name) in enumerate(ordered):
        if p > alpha / (len(ordered) - i):
            break
        result.append(name)
    return result
