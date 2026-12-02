import sim_pmos as s
C=10000e-6
G={"1M/10n/100n":(1e6,10e-9,100e-9),"1M/10n/220n":(1e6,10e-9,220e-9),"470k/10n/470n":(470e3,10e-9,470e-9),"220k/10n/1u":(220e3,10e-9,1e-6)}
print("== alleen USB ==",flush=True)
for cn in ("typ","worst"):
    for name,g in G.items():
        r=s.simulate("usb",cn,C,"regular",g,"weak" if cn=="worst" else "typ")
        print(f' {cn:5s} {name:14s} start={r["start"]} resets={r["resets"]} Iusb_piek={r["peak_usb"]:.2f}A C1>=4V na {r["t_c4"] and round(r["t_c4"],2)}s vdd_min={r["vdd_min"]:.2f} vsg_max={r["vsg_max"]:.1f}',flush=True)
print("== meter ==",flush=True)
for cn in ("typ","worst"):
    for kind in ("regular","regular-noPS","stress-no11b"):
        for name,g in G.items():
            r=s.simulate("meter",cn,C,kind,g,"weak" if cn=="worst" else "typ")
            print(f' {cn:5s} {kind:13s} {name:14s} start={r["start"] and round(r["start"],2)} resets={r["resets"]} vdd_min={r["vdd_min"]:.2f} vr_min={r["vr_min"]:.2f}',flush=True)
