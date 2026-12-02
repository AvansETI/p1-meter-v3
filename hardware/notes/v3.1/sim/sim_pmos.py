"""P-MOSFET soft-start between VBUS (ESP rail) and C1. Source+gate-RC on the VBUS side, drain on C1,
so the body diode blocks USB -> C1 and conducts C1 -> VBUS. Extends hardware/scripts/sim.py."""
import math, sys
sys.path.insert(0, __file__.rsplit("/",1)[0])
import sim

DT = 50e-6
IS_BD = 0.2 * math.exp(-0.7 / 0.0517)  # body diode: 0.7 V @ 0.2 A
MOS = {"ic": dict(ideal=True, ron=0.2), "icw": dict(ideal=True, ron=0.3), "typ": dict(K=0.6, vth=1.0), "weak": dict(K=0.35, vth=1.5)}  # K: A/V^2, Rds(on)@Vov=4 V: 0.21 / 0.36 ohm


def i_cd(vc, vr, vg, m):
    """Current C1 -> VBUS (A); negative = VBUS charges C1. Channel + body diode."""
    if m.get("ideal"):
        return max(0.0, (vc - vr) / m["ron"])  # ideal-diode IC: Ron, blocks reverse
    vds = vc - vr
    s = max(vc, vr)
    vov = s - vg - m["vth"]
    ich = 0.0
    if vov > 0:
        a = abs(vds)
        i = m["K"] * a * (2 * vov - a) if a < vov else m["K"] * vov * vov
        ich = i if vds >= 0 else -i
    ibd = IS_BD * (math.exp(min(vds, 1.3) / 0.0517) - 1) if vds > 0 else 0.0
    return ich + ibd


def bisect(f, lo, hi, n=22):
    for _ in range(n):
        mid = 0.5 * (lo + hi)
        if f(mid) > 0:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def simulate(mode, cname, c_nom, kind, g, mos="typ", t_end=2.5):
    Rg, Cg, Cm = g
    p = sim.corner(cname)
    m = MOS[mos]
    worst = cname == "worst"
    vusb, r_usb = (4.75, 0.5) if worst else (5.0, 0.3)
    c = c_nom * p["c_tol"]
    i_lim = p["vbe_q2"] / p["rs"]
    prof = sim.esp_profile(kind, p["led"])
    n = int(t_end / DT)
    vb = 0.0
    vg = 0.0
    vr = 0.0
    vr_prev = 0.0
    released = None
    below_since = 0.0
    resets = 0
    i_load = 0.0
    i_usb = 0.0
    vdd = 0.0
    vdd_min = 9.0
    vr_min = 9.0
    peak_usb = 0.0
    vsg_max = 0.0
    t_c4 = None
    first_release = None
    for k in range(n):
        t = k * DT
        vdd_est = min(3.3, vr)
        if vdd_est >= p["vtrip"]:
            if released is None and t - below_since >= 0.150:
                released = t
                if first_release is None:
                    first_release = t
        else:
            if released is not None:
                resets += 1
            released = None
            below_since = t
        i_esp = prof(t - released) if released is not None else 0.0
        i_load = i_esp + p["ldo_iq"] if vr > 1.0 else 0.0
        # limiter (Q1/Q2/Rs) fed from node A
        i_pass = i_b = 0.0
        for _ in range(6):
            if mode == "meter":
                i_d1 = i_pass + i_b + p["i_dr"]
                va = p["vm"] - p["r_cable"] * i_d1 - sim.vf_1n5817(i_d1, p["d_extra"])
            else:
                va = vr - 0.6 - p["d_extra"]  # via D2 (BAT85)
            i_b = max(0.0, (va - (i_pass + i_b) * p["rs"] - 0.72) / p["rb"])
            i_res = max(0.0, (va - vb - 0.05) / (p["rs"] + 0.3))
            i_pass = min(i_res, max(0.0, i_lim - i_b))
        if mode == "meter":
            vr = bisect(lambda v: i_cd(vb, v, vg, m) - i_load, 0.0, max(vb, 0.01))
            icd = i_load
        else:
            i_q1 = i_pass + i_b + p["i_dr"]
            vr = bisect(lambda v: (vusb - v) / r_usb - i_load - i_q1 + i_cd(vb, v, vg, m), 0.0, vusb)
            icd = i_cd(vb, vr, vg, m)
            i_usb = (vusb - vr) / r_usb
            peak_usb = max(peak_usb, i_usb)
        i_c = i_pass - icd
        dvb = i_c * DT / c
        vb += dvb
        vg += (Cg * (vr - vr_prev) + Cm * dvb - DT * vg / Rg) / (Cg + Cm)
        vr_prev = vr
        vsg_max = max(vsg_max, vr - vg)
        if t_c4 is None and vb >= 4.0:
            t_c4 = t
        vdd = min(3.3, vr - p["ldo_ron"] * i_esp) if vr > 0 else 0.0
        if released is not None and vdd < p["vtrip"]:
            resets += 1
            released = None
            below_since = t
        if t > 1.5:
            vdd_min = min(vdd_min, vdd)
            vr_min = min(vr_min, vr)
    return dict(resets=resets, vdd_min=vdd_min, vr_min=vr_min, start=first_release, peak_usb=peak_usb, t_c4=t_c4, vsg_max=vsg_max, vb_end=vb)
