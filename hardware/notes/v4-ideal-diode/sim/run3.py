import sim_pmos as s
G=(1e6,1e-6,1e-7)
for C in (10000e-6,):
  print("== alleen USB, ideal-diode-IC (Ron 0,2 / 0,3 ohm) ==",flush=True)
  for cn,m in (("typ","ic"),("worst","icw")):
    for kind in ("regular","stress"):
        r=s.simulate("usb",cn,C,kind,G,m)
        print(f' {cn:5s} {kind:8s} start={r["start"]} resets={r["resets"]} Iusb_piek={r["peak_usb"]:.2f}A C1>=4V na {r["t_c4"] and round(r["t_c4"],2)}s vdd_min={r["vdd_min"]:.2f}',flush=True)
  print("== meter ==",flush=True)
  for cn,m in (("typ","ic"),("worst","icw")):
    for kind in ("regular","regular-noPS","stress-no11b","stress"):
        r=s.simulate("meter",cn,C,kind,G,m)
        print(f' {cn:5s} {kind:13s} start={r["start"] and round(r["start"],2)} resets={r["resets"]} vdd_min={r["vdd_min"]:.2f} vr_min={r["vr_min"]:.2f}',flush=True)
print("== MOSFET soft-start 1M/1u/100n (tau 1,1 s) ==")
for cn,m in (("typ","typ"),("worst","weak")):
    r=s.simulate("usb",cn,10000e-6,"regular",G,m)
    print(f' USB {cn:5s} Iusb_piek={r["peak_usb"]:.2f}A C1>=4V na {r["t_c4"] and round(r["t_c4"],2)}s',flush=True)
    r=s.simulate("meter",cn,10000e-6,"regular-noPS",G,m)
    print(f' meter {cn:5s} resets={r["resets"]} vdd_min={r["vdd_min"]:.2f}',flush=True)
