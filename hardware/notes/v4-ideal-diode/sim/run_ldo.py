import sim_d5b as s
orig = s.corner
for ron in (0.3, 0.5):
    def c(name, ron=ron):
        p = orig(name); p["ldo_ron"] = ron; return p
    s.corner = c
    s.D5 = False
    print(f"== eigen LDO, ron-equivalent {ron} ohm (dropout ca. {ron*0.35:.2f} V bij 0,35 A) ==", flush=True)
    for cn in ("worst",):
        for C in (3300e-6, 4700e-6, 6800e-6, 10000e-6):
            row = []
            for kind in ("regular", "regular-noPS", "stress-no11b", "stress"):
                r = s.simulate(cn, C, kind)
                row.append(f'{kind}: res={r["resets"]} vdd={r["vdd_min"]:.2f}')
            print(f' {cn} {C*1e6:6.0f}uF ' + ' | '.join(row), flush=True)
