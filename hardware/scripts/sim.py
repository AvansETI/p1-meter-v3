"""Time-domain model of the P1 kit v3 power path (ESP32-C3 on LOLIN C3 Mini).

Meter +5V -> cable -> D1 (1N5817) -> node A -> current limiter (Rs, Q1 BD140, Q2 BC557)
-> node B (C1 + board VBUS) -> ME6211C33 -> ESP32-C3. MCP120-300 resets the ESP when VDD < Vtrip.
All component values come from the datasheets listed in the design document.
"""
import json
import math
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

DT = 10e-6  # s


def corner(name):
    common = dict(rs=3.3, rb=560.0, esr=0.014, ldo_iq=60e-6, i_dr=0.010)
    if name == "typ":
        return dict(common, vm=5.1, r_cable=0.45, vbe_q2=0.62, d_extra=0.0, c_tol=1.0, ldo_ron=1.3, vtrip=2.925, led=0.005)
    if name == "worst":
        # Low meter voltage (DSMR min at 250 mA), 2 m thin cable, hot (lowest Vbe -> lowest limit),
        # capacitor -20 %, worst diode, weak LDO, highest supervisor trip point.
        return dict(common, vm=4.9, r_cable=0.85, vbe_q2=0.52, d_extra=0.05, c_tol=0.8, ldo_ron=1.6, vtrip=3.0, led=0.006)
    if name == "maxcurrent":
        # Cold, highest Vbe -> highest current limit (meter overload check).
        return dict(common, vm=5.5, r_cable=0.2, vbe_q2=0.75, d_extra=0.0, c_tol=1.0, ldo_ron=1.3, vtrip=2.925, led=0.005)
    raise ValueError(name)


def vf_1n5817(i, extra):
    """Typical 1N5817 forward voltage at 25 C, fitted to Vishay fig. 3 (0.28 V @ 0.1 A, 0.40 V @ 1 A)."""
    i = max(i, 1e-6)
    return 0.052 * math.log(i / 4.6e-4) + extra if i > 4.6e-4 else 0.0 + extra


def esp_profile(kind, led):
    """Returns f(t_since_reset_release) -> current drawn by the board from VBUS (A).

    ESP32-C3 datasheet table 5-7/5-8: TX 802.11b 21 dBm 335 mA, 802.11g 285 mA, RX 84 mA,
    CPU 160 MHz 23-28 mA. Board extras: flash, LED off, pull-up: +5 mA.
    """
    cpu = 0.028 + 0.005 + led  # CPU, flash/pull-up, RGB status LED
    tx_b = 0.335 + cpu
    tx_g = 0.285 + cpu
    rx = 0.084 + cpu

    def frame_ms(bytes_, rate_mbps):
        return (bytes_ * 8 / rate_mbps) / 1000 + (0.192 if rate_mbps <= 11 else 0.020)

    def f(t):
        if t < 0:
            return 0.0
        if t < 0.30:  # boot from flash
            return 0.045
        t2 = t - 0.30
        if t2 < 0.40:  # WiFi start: RF calibration, scan, auth/assoc/DHCP at 1 Mbps (management frames)
            ph = t2 % 0.040
            return tx_b if ph < 0.002 else rx
        t3 = t2 - 0.40
        sec = t3 % 1.0
        if kind == "regular":
            # Power save on (default in Arduino-ESP32): modem sleep, DTIM1 beacon window every 102.4 ms.
            base = rx if (t3 % 0.1024) < 0.004 else cpu
            # Every second: MQTT publish of a ~1.2 kB telegram. Worst rate allowed by default: 802.11b 1 Mbps.
            tx = frame_ms(1250, 1.0) / 1000
            if 0.5 <= sec < 0.5 + tx:
                return tx_b
            if 0.5 + tx <= sec < 0.5 + tx + 0.003:
                return rx  # TCP ACK
            return base
        if kind == "regular-noPS":
            tx = frame_ms(1250, 1.0) / 1000
            if 0.5 <= sec < 0.5 + tx:
                return tx_b
            return rx
        if kind == "stress":
            # Power save off, poor link: 7 back-to-back attempts of a 1500 B frame at 1 Mbps, every second.
            tx = frame_ms(1500, 1.0) / 1000
            slot = tx + 0.0006
            k = (sec - 0.5) / slot if sec >= 0.5 else -1
            if 0 <= k < 7 and (sec - 0.5) % slot < tx:
                return tx_b
            return rx
        if kind == "stress-no11b":
            tx = frame_ms(1500, 6.0) / 1000
            slot = tx + 0.0006
            k = (sec - 0.5) / slot if sec >= 0.5 else -1
            if 0 <= k < 7 and (sec - 0.5) % slot < tx:
                return tx_g
            return rx
        raise ValueError(kind)

    return f


def simulate(corner_name, c_nom, kind, t_end=3.4):
    p = corner(corner_name)
    c = c_nom * p["c_tol"]
    i_lim = p["vbe_q2"] / p["rs"]  # Q2 turns on when I*Rs reaches its Vbe
    n = int(t_end / DT)
    vb = 0.0  # capacitor voltage (uncharged at plug-in)
    released_at = None
    reset_below_since = 0.0
    profile = esp_profile(kind, p["led"])
    out = {k: np.zeros(n) for k in ("t", "va", "vb", "vdd", "i_meter", "i_load", "reset")}
    resets = 0
    for k in range(n):
        t = k * DT
        # ESP state from the supervisor (MCP120: hold reset 150..700 ms, use 150 ms worst for charging).
        vdd_est = min(3.3, vb)
        if vdd_est >= p["vtrip"]:
            if reset_below_since is not None and released_at is None:
                if t - reset_below_since >= 0.150:
                    released_at = t
        else:
            if released_at is not None:
                resets += 1
            released_at = None
            reset_below_since = t
        i_esp = profile(t - released_at) if released_at is not None else 0.0
        i_load = i_esp + p["ldo_iq"] if vb > 1.0 else 0.0
        # Base drive of Q1 (passes through Rs) and Data Request current, both from node A.
        # Limiter: resistive (Rs + saturated Q1) until the limit, then constant current.
        # Solve node A and the pass current by fixed-point iteration.
        i_pass, i_b = 0.0, 0.0
        for _ in range(8):
            i_d1 = i_pass + i_b + p["i_dr"]
            va = p["vm"] - p["r_cable"] * i_d1 - vf_1n5817(i_d1, p["d_extra"])
            # Q1 base sits one Vbe below its emitter; Rb pulls it to ground.
            i_b = max(0.0, (va - (i_pass + i_b) * p["rs"] - 0.72) / p["rb"])
            i_res = max(0.0, (va - vb - 0.05) / (p["rs"] + 0.3))
            i_pass = min(i_res, max(0.0, i_lim - i_b))
        i_q2 = i_b if i_res >= i_lim - i_b else 0.0  # Q2 diverts Rb current while limiting
        i_meter = i_pass + i_b + p["i_dr"] + i_q2
        # Capacitor (with ESR) supplies the difference.
        i_c = i_pass - i_load
        vb = vb + i_c * DT / c
        vb_term = vb + i_c * p["esr"]
        vdd = min(3.3, vb_term - p["ldo_ron"] * i_esp) if vb_term > 0 else 0.0
        if released_at is not None and vdd < p["vtrip"]:
            resets += 1
            released_at = None
            reset_below_since = t
        out["t"][k] = t
        out["va"][k] = va
        out["vb"][k] = vb_term
        out["vdd"][k] = max(vdd, 0)
        out["i_meter"][k] = i_meter
        out["i_load"][k] = i_load
        out["reset"][k] = 0 if released_at is not None else 1
    run = out["t"] > 1.5  # after start-up
    return dict(
        out=out,
        corner=corner_name,
        c=c_nom,
        kind=kind,
        resets=resets,
        i_lim=i_lim,
        vdd_min=float(out["vdd"][run].min()),
        vb_min=float(out["vb"][run].min()),
        vb_steady=float(np.median(out["vb"][run])),
        i_meter_max=float(out["i_meter"].max()),
        release=float(out["t"][np.argmax(out["reset"] == 0)]) if (out["reset"] == 0).any() else None,
    )


def plot(results, path, title, window=None):
    fig, axes = plt.subplots(3, 1, figsize=(9, 7.2), sharex=True)
    for r in results:
        o = r["out"]
        lbl = f'{r["corner"]}, {r["c"]*1e6:.0f} µF' + ("" if r["kind"] in ("regular", "regular-noPS") else f', {r["kind"]}')
        sel = slice(None)
        t0 = 0.0
        if window:
            # Window relative to the n-th publish of this run (release + boot + WiFi start + 0.5 s + n s).
            t0 = r["release"] + 0.30 + 0.40 + 0.5 + window[2]
            sel = (o["t"] >= t0 + window[0]) & (o["t"] <= t0 + window[1])
        t = (o["t"][sel] - t0) * (1000 if window else 1)
        axes[0].plot(t, o["vb"][sel], label=lbl)
        axes[1].plot(t, o["vdd"][sel], label=lbl)
        axes[2].plot(t, o["i_meter"][sel] * 1000, label=lbl)
    axes[0].set_ylabel("V_B buffer (V)")
    axes[1].set_ylabel("VDD ESP (V)")
    axes[1].axhline(3.0, color="#c0392b", lw=0.8, ls="--")
    axes[1].text(0.01, 3.02, "3,0 V: ESP32-C3 min / MCP120 trip max", color="#c0392b", fontsize=8, transform=axes[1].get_yaxis_transform())
    axes[2].set_ylabel("I meter (mA)")
    axes[2].axhline(250, color="#c0392b", lw=0.8, ls="--")
    axes[2].text(0.01, 253, "250 mA: DSMR I_L_CONT", color="#c0392b", fontsize=8, transform=axes[2].get_yaxis_transform())
    axes[2].set_xlabel("tijd vanaf begin van het zenden (ms)" if window else "tijd na inpluggen (s)")
    for a in axes:
        a.grid(alpha=0.3)
    axes[0].legend(fontsize=8, loc="lower right")
    fig.suptitle(title, fontsize=11)
    fig.tight_layout()
    fig.savefig(path, dpi=160)
    plt.close(fig)


if __name__ == "__main__":
    outdir = sys.argv[1]
    summary = []
    runs = {}
    for c in (4700e-6, 6800e-6, 10000e-6):
        for cn in ("typ", "worst"):
            for kind in ("regular", "regular-noPS", "stress", "stress-no11b"):
                r = simulate(cn, c, kind)
                runs[(c, cn, kind)] = r
                summary.append({k: r[k] for k in ("corner", "c", "kind", "resets", "vdd_min", "vb_min", "vb_steady", "i_meter_max", "release", "i_lim")})
    rmax = simulate("maxcurrent", 10000e-6, "stress")
    summary.append({k: rmax[k] for k in ("corner", "c", "kind", "resets", "vdd_min", "vb_min", "vb_steady", "i_meter_max", "release", "i_lim")})
    json.dump(summary, open(f"{outdir}/summary.json", "w"), indent=1)
    C = 10000e-6
    plot([runs[(C, "typ", "regular")], runs[(C, "worst", "regular")]], f"{outdir}/sim-startup.png", "Inpluggen in de meter, opstarten en normaal bedrijf (10 000 µF)")
    plot([runs[(C, "typ", "regular")], runs[(C, "worst", "regular")]], f"{outdir}/sim-burst.png", "Inzoom: MQTT-bericht van 1250 B op 802.11b 1 Mbit/s (traagste snelheid)", window=(-0.005, 0.06, 1))
    plot([runs[(c, "worst", "regular-noPS")] for c in (4700e-6, 6800e-6, 10000e-6)], f"{outdir}/sim-compare.png", "Condensatorkeuze: slechtste hoek, WiFi zonder stroombesparing", window=(-0.005, 0.08, 0))
    plot([runs[(6800e-6, "worst", "stress")], runs[(C, "worst", "stress")], runs[(C, "worst", "stress-no11b")]], f"{outdir}/sim-stress.png", "Stresstest: 7× herhaling van 1500 B (slechte verbinding), slechtste hoek", window=(-0.005, 0.12, 0))
    plot([rmax], f"{outdir}/sim-maxcurrent.png", "Maximale meterstroom: koud, hoogste V_BE van Q2 (stroomgrens 227 mA)")
    for s in summary:
        print(f'{s["corner"]:10s} {s["c"]*1e6:6.0f}uF {s["kind"]:13s} resets={s["resets"]} VB_steady={s["vb_steady"]:.2f} VB_min={s["vb_min"]:.2f} VDD_min={s["vdd_min"]:.2f} Imeter_max={s["i_meter_max"]*1000:.0f}mA Ilim={s["i_lim"]*1000:.0f}mA release={s["release"]}')
