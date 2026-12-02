"""Verification of SmartMeter v3.1 before ordering a prototype.

1. Netlist check: the nets of pcb/v3.1/smartmeter-v3.1.kicad_pcb against the intended schematic (written down independently
   below), copper connectivity (unconnected / shorts) and track widths against the currents.
2. Meter mode: time-domain model of the power path with the own LDO (U3, MCP1825S) feeding the 3V3 pin.
3. USB-only start: charge of C1 through D2 + limiter and through the body diode of U3 from the 3V3 rail of the LOLIN.
4. Static power / thermal numbers.

Run: python3 verify_v31.py   (system python with pcbnew; sim.py in the same folder)
"""

import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sim as base

BOARD = os.path.join(HERE, "..", "..", "..", "pcb", "v3.1", "smartmeter-v3.1.kicad_pcb")

# ------------------------------------------------------------------------------------------------ 1. netlist
EXPECTED = {
    "GND": {
        "C1.2",
        "C2.2",
        "U3.2",
        "R2.2",
        "U2.3",
        "J1.3",
        "J1.6",
        "J2.3",
        "J2.6",
        "U1.2",
        "H1.1",
        "H2.1",
        "H3.1",
    },
    "P1_5V": {"D1.2", "J1.1", "J2.1"},  # meter +5 V, anode of D1
    "A": {"D1.1", "R1.1", "Q2.3", "D4.2"},  # after D1: Q2 emitter, Rs, anode of D4
    "E": {"R1.2", "Q1.1", "Q2.2"},  # Rs - Q1 emitter - Q2 base
    "BASE": {"Q1.3", "Q2.1", "R2.1"},  # Q2 collector drives Q1 base, Rb to GND
    "B": {"Q1.2", "C1.1", "U3.1"},  # Q1 collector, C1+, LDO input
    "REQ": {"D4.1", "D2.1", "J1.2", "J2.2"},                # Data Request pins: from A via D4, from VBUS via D2
    "VBUS": {"U1.1", "D2.2"},  # LOLIN 5V pin only to the anode of D2
    "3V3": {
        "U3.3",
        "C2.1",
        "U1.16",
        "U2.2",
        "R3.1",
    },  # LDO output -> LOLIN 3V3 pin, supervisor, pull-up
    "EN": {"U1.9", "U2.1"},
    "RX": {"U1.6", "R3.2", "D3.2"},  # GPIO10 = P1_RX_PIN in the firmware
    "DATA": {"D3.1", "J1.5", "J2.5"},
}
# footprint pin functions that matter (checked against datasheets)
PINOUT = {
    "Q1 BD140 (TO-126)": "1 E, 2 C, 3 B -> pads E / B(coll.) / BASE",
    "Q2 BC557 (TO-92)": "1 C, 2 B, 3 E -> pads BASE(coll.) / E(base) / A(emitter)",
    "U2 MCP120 (TO-92)": "1 RST, 2 VDD, 3 VSS -> EN / 3V3 / GND",
    "U3 MCP1825S (TO-220)": "1 VIN, 2 GND(tab), 3 VOUT -> B / GND / 3V3 (datasheet table 3-1)",
    "D1 1N5817": "pad1 = cathode -> A, pad2 = anode -> P1_5V",
    "D2 1N5817": "pad1 = cathode -> REQ, pad2 = anode -> VBUS",
    "D4 1N5817": "pad1 = cathode -> REQ, pad2 = anode -> A",
    "D3 BAT85": "pad1 = cathode -> DATA, pad2 = anode -> RX",
}


def check_board():
    import pcbnew

    b = pcbnew.LoadBoard(BOARD)
    nets = {}
    for f in b.GetFootprints():
        for p in f.Pads():
            n = p.GetNetname()
            if n:
                nets.setdefault(n, set()).add(f"{f.GetReference()}.{p.GetNumber()}")
    ok = True
    print("== 1. Netlist (board vs. intended) ==")
    for n, exp in EXPECTED.items():
        got = nets.get(n, set())
        if got != exp:
            ok = False
            print(
                f"  MISMATCH {n}: missing {sorted(exp - got)} extra {sorted(got - exp)}"
            )
    extra = set(nets) - set(EXPECTED)
    if extra:
        ok = False
        print("  unexpected nets with pads:", {n: sorted(nets[n]) for n in extra})
    print(
        "  netlist identical to the intended schematic" if ok else "  NETLIST DIFFERS"
    )
    # copper: widths per net
    widths = {}
    for t in b.GetTracks():
        widths.setdefault(t.GetNetname(), []).append(t.GetWidth() / 1e6)
    print(
        "  track widths (mm) per net: "
        + ", ".join(f"{n} {min(w):.2f}-{max(w):.2f}" for n, w in sorted(widths.items()))
    )
    return ok


# IPC-2221 external layers, 1 oz (35 um), 10 K rise
def ipc_current(width_mm, dt=10.0):
    area_mil2 = (width_mm / 0.0254) * 1.378
    return 0.048 * dt**0.44 * area_mil2**0.725


# ------------------------------------------------------------------------------------------------ 2. meter mode
DT = 20e-6


def vf_d5(i):
    """1N5817 (Vishay fig. 3), same fit as base.vf_1n5817."""
    return base.vf_1n5817(i, 0.0)


def ldo_drop(i, ron):
    return ron * i


def meter_sim(corner, c_nom, kind, d5=False, t_end=3.4, esr=0.014):
    p = base.corner(corner)
    # U3 = MCP1825S: dropout 210 mV typ / 350 mV max at 500 mA -> 0.42 / 0.70 ohm; VOUT 3.3 V +-2.5 %; Iq 120/220 uA.
    ron = 0.42 if corner == "typ" else 0.70
    vout = 3.3 if corner == "typ" else 3.3 * 0.975
    p["vtrip"] = 2.925 if corner == "typ" else 3.075
    c = c_nom * p["c_tol"]
    i_lim = p["vbe_q2"] / p["rs"]
    n = int(t_end / DT)
    vb = 0.0
    released_at = None
    below_since = 0.0
    resets = 0
    prof = base.esp_profile(kind, 0.003)  # status = WS2812B on the LOLIN at level 16
    vdd_min = 9.0
    vb_min = 9.0
    i_meter_max = 0.0
    rel = None
    for k in range(n):
        t = k * DT
        drop0 = 0.02 + (vf_d5(0.01) if d5 else 0.0)
        vdd_est = min(vout, vb - drop0)
        if vdd_est >= p["vtrip"]:
            if released_at is None and t - below_since >= 0.150:
                released_at = t
                rel = rel if rel is not None else t
        else:
            if released_at is not None:
                resets += 1
            released_at = None
            below_since = t
        i_esp = prof(t - released_at) if released_at is not None else 0.0
        i_load = (
            i_esp + 0.00032 if vb > 1.0 else 0.0
        )  # LDO Iq 220 uA + ME6211 back-feed leakage ~100 uA
        i_pass, i_b = 0.0, 0.0
        for _ in range(8):
            i_d1 = i_pass + i_b + p["i_dr"]
            va = p["vm"] - p["r_cable"] * i_d1 - base.vf_1n5817(i_d1, p["d_extra"])
            i_b = max(0.0, (va - (i_pass + i_b) * p["rs"] - 0.72) / p["rb"])
            i_res = max(0.0, (va - vb - 0.05) / (p["rs"] + 0.3))
            i_pass = min(i_res, max(0.0, i_lim - i_b))
        i_q2 = i_b if i_res >= i_lim - i_b else 0.0
        i_meter = i_pass + i_b + p["i_dr"] + i_q2
        vb += (i_pass - i_load) * DT / c
        vb_t = vb + (i_pass - i_load) * esr
        if released_at is not None:
            drop = ldo_drop(i_esp, ron) + (vf_d5(i_esp) if d5 else 0.0)
            vdd = min(vout, vb_t - drop)
            if vdd < p["vtrip"]:
                resets += 1
                released_at = None
                below_since = t
        else:
            vdd = min(vout, vb_t - drop0)
        if t > 1.5:
            vdd_min = min(vdd_min, vdd)
            vb_min = min(vb_min, vb_t)
        i_meter_max = max(i_meter_max, i_meter)
    return dict(
        resets=resets,
        vdd_min=vdd_min,
        vb_min=vb_min,
        i_lim=i_lim,
        i_meter_max=i_meter_max,
        release=rel,
    )


def run_meter():
    print(
        "\n== 2. Meter mode: own LDO U3 on the 3V3 pin (worst case: 4.9 V meter, 0.85 ohm cable, hot, C -20 %, dropout 0.35 V max, VOUT -2.5 %, trip 3.075 V) =="
    )
    for d5 in (False, True):
        print(
            f"  {'with 1N5817 in series with U3 input (variant D5)' if d5 else 'as designed (no series diode)'}"
        )
        for c in (6800e-6, 10000e-6):
            for corner in ("typ", "worst"):
                row = []
                for kind in ("regular", "regular-noPS", "stress-no11b", "stress"):
                    r = meter_sim(corner, c, kind, d5)
                    row.append(
                        f"{kind}: res={r['resets']} VDDmin={r['vdd_min']:.2f} VBmin={r['vb_min']:.2f}"
                    )
                print(f"   {c * 1e6:5.0f} uF {corner:5s} | " + " | ".join(row))
    r = meter_sim("worst", 6800e-6, "regular")
    print(
        f"  meter current: limit {r['i_lim'] * 1000:.0f} mA (worst/hot), max seen {r['i_meter_max'] * 1000:.0f} mA; start (release) at {r['release']:.2f} s"
    )
    rc = base.corner("maxcurrent")
    print(
        f"  cold/high Vbe: limit {rc['vbe_q2'] / rc['rs'] * 1000:.0f} mA (DSMR continuous 250 mA)"
    )


# ------------------------------------------------------------------------------------------------ 3. USB-only start
def vf_bat85(i, worst=False):
    """BAT85 (Vishay): ~0.4 V @ 10 mA typ; fit with ln slope 90 mV/decade-e, +0.15 V for the max limit."""
    i = max(i, 1e-4)
    return 0.40 + 0.09 * math.log(i / 0.01) + (0.15 if worst else 0.0)


def usb_start(c_nom, i_fold, worst, path_a=True):
    """C1 empty at plug-in. ME6211 on the LOLIN (VBUS -> 3V3, limit 0.5 A, foldback i_fold) is the 3V3 source.
    Paths charging C1: (a) VBUS -> D2 -> A -> R1/Q1 (limiter), (b) 3V3 -> body diode of U3 -> B while B < 3V3 - 0.55 V."""
    vusb = 4.75 if worst else 5.0
    c = c_nom * (0.8 if worst else 1.0)
    vbe = 0.52 if worst else 0.62
    i_lim = vbe / 3.3
    dt = 20e-6
    vb = 0.0
    t = 0.0
    peak = 0.0
    t_rail = None
    while t < 1.0:
        # path (a)
        i_a = i_lim if path_a else 0.0
        for _ in range(6):
            va = vusb - vf_bat85(i_a, worst)
            i_a = max(0.0, min(i_lim, (va - vb - 0.3) / 3.6)) if path_a else 0.0
        # path (b): the 3V3 rail is held down by the ME6211 current limit while C1 charges through U3's body diode.
        # Limit of the ME6211: foldback value at low output voltage, rising to 0.5 A at 3.3 V (shape assumed).
        rev_r = 0.3

        def lim(v):
            return i_fold + (0.5 - i_fold) * min(1.0, max(0.0, (v - 0.5) / 2.8))

        def i_rev_at(v):
            return max(0.0, (v - 0.55 - vb) / rev_r)

        v3 = 3.3
        if i_rev_at(3.3) > lim(3.3):
            lo, hi = 0.0, 3.3
            for _ in range(40):
                mid = (lo + hi) / 2
                if i_rev_at(mid) > lim(mid):
                    hi = mid
                else:
                    lo = mid
            v3 = lo
        i_rev = i_rev_at(v3)
        i_usb = i_a + i_rev + 0.005
        peak = max(peak, i_usb)
        vb += (i_a + i_rev) * dt / c
        if t_rail is None and v3 >= 3.29:
            t_rail = t
        if t_rail is not None and (vb > 3.3 and i_a < 0.02 or (not path_a and i_rev < 0.005)):
            break
        t += dt
    return dict(peak=peak, t_rail=t_rail, t_end=t, vb=vb, i_lim=i_lim)


def run_usb():
    print(
        "\n== 3. USB-only start (C1 empty), ESP powered by the ME6211 on the LOLIN; D2 only feeds the Data Request pins (REQ), so C1 charges only through U3's body diode =="
    )
    print(
        "   ME6211 foldback current is not verified (search results: ~50-120 mA short-circuit, 500 mA max)."
    )
    for c in (6800e-6, 10000e-6):
        for worst in (False, True):
            for fold in (0.07, 0.5):
                r = usb_start(c, fold, worst, path_a=False)
                print(
                    f"   {c * 1e6:5.0f} uF {'worst' if worst else 'typ  '} foldback {fold * 1000:3.0f} mA: USB peak {r['peak'] * 1000:4.0f} mA, 3V3 rail at 3.3 V after {r['t_rail'] * 1000:5.0f} ms (ESP released 150 ms later), C1 charged to {r['vb']:.2f} V after {r['t_end']:.2f} s"
                )


# ------------------------------------------------------------------------------------------------ 4. static
def run_usb_variant():
    print("   variant 'REQ': D2 feeds only the Data Request pin (extra diode from A), no charging of C1 from USB through the limiter:")
    for c in (6800e-6, 10000e-6):
        for worst in (False, True):
            for fold in (0.12, 0.5):
                r = usb_start(c, fold, worst, path_a=False)
                print(f"   {c*1e6:5.0f} uF {'worst' if worst else 'typ  '} foldback {fold*1000:3.0f} mA: USB peak {r['peak']*1000:4.0f} mA, C1 ends at {r['vb']:.2f} V")


def run_request_level():
    """Data Request level: DSMR 5.0.2 par. 5.7.1 / 5.8: HIGH 4.0-5.5 V at 4-10 mA; meter +5V 4.9-5.5 V (250 mA)."""
    print("\n== 5. Data Request level (limit 4.0 V min, 4-10 mA) ==")
    for name, vm, rc, extra, i_a, dcold in (("typ", 5.0, 0.45, 0.0, 0.08, 0.0), ("worst", 4.9, 0.85, 0.05, 0.17, 0.0), ("worst + cold D4", 4.9, 0.85, 0.05, 0.17, 0.10)):
        a = vm - rc * i_a - base.vf_1n5817(i_a, extra)
        req = a - (base.vf_1n5817(0.010, extra) + dcold)
        print(f"   {name:16s}: A = {a:.2f} V at {i_a*1000:.0f} mA, REQ = {req:.2f} V (margin {req-4.0:+.2f} V); USB: {4.75-base.vf_1n5817(0.010, 0.05):.2f} V min")


def run_static():
    print("\n== 4. Static numbers ==")
    for name, vbe, vm in (
        ("typ", 0.62, 5.1),
        ("hot/low", 0.52, 4.9),
        ("cold/high", 0.75, 5.5),
    ):
        il = vbe / 3.3
        print(
            f"   limiter {name:9s}: I_lim {il * 1000:4.0f} mA, R1 dissipation {il * il * 3.3:.2f} W (0.6 W part), "
            f"Q1 at output short (VA~{vm - 0.35:.1f} V): {il * (vm - 0.35):.2f} W -> dT {il * (vm - 0.35) * 100:.0f} K at 100 K/W (BD140 free air)"
        )
    i = 0.35
    for vb in (4.0, 4.4):
        pd = (vb - 3.3) * i
        print(
            f"   U3 at VB={vb} V, burst 0.35 A: {pd:.2f} W, dT {pd * 60:.0f} K (TO-220 free air, ~60 K/W assumed); average 60 mA: {(vb - 3.3) * 0.06:.2f} W"
        )
    print(
        f"   C1 hold-up (meter lost, 40 mA load, from 4.4 V to the 3.65 V LDO limit): {6800e-6 * 0.8 * (4.4 - 3.65) / 0.04 * 1000:.0f} ms (6800 uF -20 %)"
    )
    for w in (0.3, 0.5, 0.6, 0.8):
        print(
            f"   track {w} mm: {ipc_current(w):.2f} A at 10 K rise (IPC-2221, 1 oz, external)"
        )
    print(
        "   D2 BAT85: IF 200 mA continuous vs limiter 158-227 mA in USB charging / overload; D1 1N5817 1 A"
    )


if __name__ == "__main__":
    ok = check_board()
    for k, v in PINOUT.items():
        print(f"  pinout {k}: {v}")
    run_meter()
    run_usb()
    run_request_level()
    run_static()
    sys.exit(0 if ok else 1)
