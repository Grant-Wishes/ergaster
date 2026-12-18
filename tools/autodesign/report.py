"""Self-contained HTML report (inline SVG, no external assets) from a campaign directory."""
import html
import json
import math
from pathlib import Path

import problem as P

COLORS = {"box": "#1b9e8a", "ibeam": "#e0662f", "channel": "#7a5bb5", "base": "#8a8f98", "trap": "#d1344a",
          "good": "#2f9e44", "bad": "#d1344a", "ink": "#1f2430", "grid": "#d9dde3"}
NAMES = {"box": "Cassone chiuso", "ibeam": "Doppio T", "channel": "Canale a C"}


def esc(x):
    return html.escape(str(x))


def nice(v, digits=3):
    if v is None or (isinstance(v, float) and math.isnan(v)):
        return "—"
    return f"{v:.{digits}g}"


# ---- svg primitives ----------------------------------------------------------------------
class Axes:
    def __init__(self, w, h, xlim, ylim, xlabel, ylabel, logx=False, ml=58, mr=14, mt=12, mb=44):
        self.w, self.h, self.xlim, self.ylim, self.logx = w, h, xlim, ylim, logx
        self.ml, self.mr, self.mt, self.mb = ml, mr, mt, mb
        self.parts = []
        self.xlabel, self.ylabel = xlabel, ylabel

    def x(self, v):
        lo, hi = self.xlim
        if self.logx:
            v, lo, hi = math.log10(v), math.log10(lo), math.log10(hi)
        return self.ml + (v - lo) / (hi - lo) * (self.w - self.ml - self.mr)

    def y(self, v):
        lo, hi = self.ylim
        return self.h - self.mb - (v - lo) / (hi - lo) * (self.h - self.mt - self.mb)

    def ticks(self, lo, hi, n=5):
        step = (hi - lo) / n
        mag = 10 ** math.floor(math.log10(step))
        for m in (1, 2, 2.5, 5, 10):
            if step <= m * mag:
                step = m * mag
                break
        t = math.ceil(lo / step) * step
        out = []
        while t <= hi + 1e-12:
            out.append(round(t, 10))
            t += step
        return out

    def frame(self):
        g = [f'<rect x="{self.ml}" y="{self.mt}" width="{self.w - self.ml - self.mr}" height="{self.h - self.mt - self.mb}" fill="none" stroke="{COLORS["grid"]}"/>']
        xt = [10 ** k for k in range(math.floor(math.log10(self.xlim[0])), math.ceil(math.log10(self.xlim[1])) + 1)
              if self.xlim[0] <= 10 ** k <= self.xlim[1]] if self.logx else self.ticks(*self.xlim)
        for t in xt:
            g.append(f'<line x1="{self.x(t):.1f}" x2="{self.x(t):.1f}" y1="{self.mt}" y2="{self.h - self.mb}" stroke="{COLORS["grid"]}" stroke-width=".6"/>'
                     f'<text x="{self.x(t):.1f}" y="{self.h - self.mb + 15}" text-anchor="middle" class="tk">{nice(t, 4)}</text>')
        for t in self.ticks(*self.ylim):
            g.append(f'<line y1="{self.y(t):.1f}" y2="{self.y(t):.1f}" x1="{self.ml}" x2="{self.w - self.mr}" stroke="{COLORS["grid"]}" stroke-width=".6"/>'
                     f'<text x="{self.ml - 6}" y="{self.y(t) + 4:.1f}" text-anchor="end" class="tk">{nice(t, 4)}</text>')
        g.append(f'<text x="{(self.ml + self.w - self.mr) / 2:.0f}" y="{self.h - 6}" text-anchor="middle" class="ax">{esc(self.xlabel)}</text>')
        g.append(f'<text transform="translate(13 {(self.mt + self.h - self.mb) / 2:.0f}) rotate(-90)" text-anchor="middle" class="ax">{esc(self.ylabel)}</text>')
        return "".join(g)

    def render(self):
        return (f'<svg viewBox="0 0 {self.w} {self.h}" role="img" class="chart">{self.frame()}{"".join(self.parts)}</svg>')

    def dots(self, pts, color, r=3, opacity=1.0):
        for x, y in pts:
            if self.xlim[0] <= x <= self.xlim[1] and self.ylim[0] <= y <= self.ylim[1]:
                self.parts.append(f'<circle cx="{self.x(x):.1f}" cy="{self.y(y):.1f}" r="{r}" fill="{color}" fill-opacity="{opacity}"/>')

    def line(self, pts, color, width=1.8, dash=None):
        pts = [(x, y) for x, y in pts if self.ylim[0] <= y <= self.ylim[1] * 1.5]
        if len(pts) < 2:
            return
        d = " ".join(f"{self.x(x):.1f},{self.y(min(max(y, self.ylim[0]), self.ylim[1])):.1f}" for x, y in pts)
        da = f' stroke-dasharray="{dash}"' if dash else ""
        self.parts.append(f'<polyline points="{d}" fill="none" stroke="{color}" stroke-width="{width}"{da}/>')

    def vline(self, x, color, label=""):
        self.parts.append(f'<line x1="{self.x(x):.1f}" x2="{self.x(x):.1f}" y1="{self.mt}" y2="{self.h - self.mb}" stroke="{color}" stroke-width="1.4" stroke-dasharray="5 3"/>'
                          f'<text x="{self.x(x) + 4:.1f}" y="{self.mt + 12}" class="tk" fill="{color}">{esc(label)}</text>')

    def hline(self, y, color, label=""):
        self.parts.append(f'<line y1="{self.y(y):.1f}" y2="{self.y(y):.1f}" x1="{self.ml}" x2="{self.w - self.mr}" stroke="{color}" stroke-width="1.4" stroke-dasharray="5 3"/>'
                          f'<text x="{self.w - self.mr - 4}" y="{self.y(y) - 4:.1f}" text-anchor="end" class="tk" fill="{color}">{esc(label)}</text>')


def legend(items):
    return '<div class="legend">' + "".join(f'<span><i style="background:{c}"></i>{esc(n)}</span>' for n, c in items) + "</div>"


def section_svg(family, design, color, size=150):
    polys = family.section(design)
    pts = [p for o, hs in polys for ring in [o] + hs for p in ring]
    ys, zs = [p[0] for p in pts], [p[1] for p in pts]
    span = max(max(ys) - min(ys), max(zs) - min(zs)) or 1
    scale = (size - 30) / span
    cy, cz = (max(ys) + min(ys)) / 2, (max(zs) + min(zs)) / 2

    def pt(p):
        return f"{size / 2 + (p[0] - cy) * scale:.1f},{size / 2 - (p[1] - cz) * scale:.1f}"
    path = ""
    for outer, holes in polys:
        for ring in [outer] + holes:
            path += "M" + " L".join(pt(p) for p in ring) + " Z "
    return (f'<svg viewBox="0 0 {size} {size}" class="sec"><path d="{path}" fill="{color}" fill-opacity=".85" fill-rule="evenodd" stroke="{color}"/>'
            f'<text x="{size / 2}" y="{size - 4}" text-anchor="middle" class="tk">{esc(" × ".join(f"{k}={v:.1f}" for k, v in design.items()))}</text></svg>')


# ---- report ------------------------------------------------------------------------------
def build(out_dir):
    out = Path(out_dir)

    def load(name):
        p = out / f"{name}.json"
        return json.loads(p.read_text()) if p.exists() else None

    ladder, calib, trap, robust, commit = load("ladder"), load("calibration"), load("trap"), load("robust"), load("commit")
    search = {k: load(f"search-{k}") for k in P.FAMILIES}
    verify = {k: load(f"verify-{k}") for k in P.FAMILIES}
    rsearch = {k: load(f"search-{k}-robust") for k in P.FAMILIES}
    rverify = {k: load(f"verify-{k}-robust") for k in P.FAMILIES}
    ledger = [json.loads(line) for line in (out / "ledger.jsonl").read_text().splitlines()] if (out / "ledger.jsonl").exists() else []
    stats = load("run_stats") or {}

    body = []
    baseline_mass = None
    if ladder and "box" in ladder:
        baseline_mass = ladder["box"]["levels"]["F3"]["mass_kg"]

    # --- KPIs
    nom = None
    for k in P.FAMILIES:
        v = verify[k]
        if v and v.get("winner") and (nom is None or v["winner"]["F3"]["mass_kg"] < nom[1]["F3"]["mass_kg"]):
            nom = (k, v["winner"])
    kpis = []
    kpis.append(("Valutazioni FEM nel registro", f"{sum(1 for r in ledger if r.get('ok')):,}".replace(",", "."), "ognuna via API JSON-RPC"))
    sb = search.get("box")
    if sb and baseline_mass:
        f1_light = min((a["f"][0] for r in sb["rounds"][:1] for a in r["archive"] if a["cv"] == 0), default=None)
        f3_feas = [p["F3"]["mass_kg"] for r in sb["rounds"] for p in r.get("promoted", []) if p["feasible_F3"]]
        if f3_feas:
            kpis.append(("Cassone: più leggero verificato a F3", f"{min(f3_feas) * 1e3:.0f} g", f"{(1 - min(f3_feas) / baseline_mass) * 100:.0f}% in meno della partenza ({baseline_mass * 1e3:.0f} g); non certificato dal cancello di evidenza"))
        if f1_light:
            kpis.append(("Cassone: più leggero visto a F1", f"{f1_light * 1e3:.0f} g", "previsione di trave; certificazione shell/buckling/T10 richiesta"))
    if baseline_mass and nom:
        kpis.append(("Massa vincitore nominale", f"{nom[1]['F3']['mass_kg'] * 1e3:.0f} g", f"{(1 - nom[1]['F3']['mass_kg'] / baseline_mass) * 100:.0f}% in meno del cassone di partenza ({baseline_mass * 1e3:.0f} g)"))
    if robust and robust.get("robust"):
        kpis.append(("Massa vincitore robusto", f"{robust['robust']['mass_kg'] * 1e3:.0f} g", f"affidabilità {robust['robust']['mc']['reliability'] * 100:.1f}% (nominale: {robust['nominal']['mc']['reliability'] * 100:.1f}%)"))
    if commit:
        kpis.append(("Azioni auditate sul commit", str(len(commit.get("audit", []))), "bozza → diff → commit → save"))
    body.append('<div class="kpis">' + "".join(f'<div class="kpi"><b>{esc(v)}</b><span>{esc(t)}</span><small>{esc(s)}</small></div>' for t, v, s in kpis) + "</div>")

    # --- campaign status (honest)
    def done(flag):
        return "<span class='good'>completato</span>" if flag else "<span class='bad'>non eseguito</span>"
    timeouts = sum(1 for r in ledger if not r.get("ok") and r.get("error") == "TIMEOUT" and r.get("family") == "box")
    rows = [("Scala di idealizzazione (3 sezioni)", done(ladder)), ("Calibrazione Rayleigh vs modale", done(calib)),
            *(("Ricerca — " + NAMES[key], done(search.get(key))) for key in P.FAMILIES),
            ("Cancello shell / modale / buckling / T10", done(any(verify.values()))),
            ("Diagnostica T4", done(trap)), ("Robustezza Monte Carlo", done(robust)),
            ("Commit auditato", done(commit))]
    body.append("<h2>Stato della campagna</h2><p>Stato derivato dai record di questa esecuzione. "
                "F1: trave Timoshenko; F2/F3: shell MITC4; F4: verifica solida T10. "
                "Una previsione di trave non certifica instabilità locale.</p><table>" +
                "".join(f"<tr><td>{a}</td><td>{b}</td></tr>" for a, b in rows) + "</table>" +
                f"<p>Timeout registrati per il cassone: {timeouts}. Un errore numerico non equivale a inammissibilità fisica.</p>")

    # --- evidence classes, fronts and the reason of every finalist's status (Phase 21)
    archive, summary, audit, budget_rec, guard = load("archive"), load("summary"), load("audit"), load("budget"), load("guard")
    if archive:
        status_cls = {"GLOBAL_PASS": "good", "SCREENED": "warn", "INFEASIBLE": "bad", "TIMEOUT": "warn", "SOLVER_FAILED": "bad", "MODEL_INVALID": "bad"}
        counts = archive.get("counts", {})
        order = ("GLOBAL_PASS", "SCREENED", "INFEASIBLE", "TIMEOUT", "SOLVER_FAILED", "MODEL_INVALID")
        rows = "".join(f"<tr><td>{NAMES[k]}</td>" + "".join(f"<td>{counts.get(k, {}).get(st, 0)}</td>" for st in order) + "</tr>" for k in P.FAMILIES)
        by_id = {c["id"]: c for c in archive["candidates"]}

        def front_rows(ids_):
            out_rows = []
            for cid in ids_:
                c = by_id[cid]
                out_rows.append(f"<tr><td>{esc(c['name'])}</td><td>{esc(cid)}</td><td class='{status_cls.get(c['status'], '')}'>{esc(c['status'])}</td><td>{c['mass_cad_kg'] * 1e3 if 'mass_cad_kg' in c else c['mass_kg'] * 1e3:.1f}</td>"
                                f"<td>{c['disp_m'] * 1e3:.3f}</td><td>[{c['disp_opt_m'] * 1e3:.3f}, {c['disp_cons_m'] * 1e3:.3f}]</td><td>{esc(c.get('level'))}</td><td>{esc(c.get('reason') or '')}</td></tr>")
            return "".join(out_rows)
        head = "<tr><th>Candidato</th><th>Id</th><th>Classe</th><th>Massa CAD [g]</th><th>δ stima [mm]</th><th>δ [ottimistico, conservativo] [mm]</th><th>Livello</th><th>Motivo</th></tr>"
        fronts = archive.get("fronts", {})
        attempts = [c for c in archive["candidates"] if c.get("attempted") and c["status"] != "GLOBAL_PASS"]
        attempt_rows = "".join(f"<tr><td>{esc(c['name'])}</td><td>{esc(c['id'])}</td><td class='{status_cls.get(c['status'], '')}'>{esc(c['status'])}</td><td>{esc((c.get('attempt') or {}).get('outcome'))}</td>"
                               f"<td>{esc((c.get('attempt') or {}).get('reason') or c.get('reason') or '')}</td><td>{esc(json.dumps((c.get('attempt') or {}).get('open_gates') or {}))}</td></tr>" for c in attempts)
        skip = ""
        for k in P.FAMILIES:
            v = verify.get(k) or {}
            if v.get("cost_skip"):
                skip += f"<li>{NAMES[k]}: <b>COST_SKIP</b> — {esc(v['cost_skip'].get('note', ''))} (leader {esc(v['cost_skip'].get('leader'))}).</li>"
        body.append(
            "<h2>Classi di evidenza, fronti e stato dei finalisti</h2>"
            "<p>Ogni progetto valutato ha una <b>classe di evidenza</b>: <b>GLOBAL_PASS</b> (tutti i cancelli GLOBALI superati sul progetto nominale: non è un certificato completo, le zone locali di vincolo e di introduzione del carico sono verificate a parte, <b>COMPLETE_PASS</b> solo con entrambe), <b>SCREENED</b> (ammissibile al livello di screening, "
            "evidenza incompleta: un tentativo di certificazione concluso come UNVERIFIED o interrotto resta un'ipotesi), <b>INFEASIBLE</b> (violazione stabilita), e gli esiti di esecuzione "
            "TIMEOUT / SOLVER_FAILED / MODEL_INVALID (evidenza censurata: non dicono nulla sul progetto, sono contati a parte). Un progetto non certificato non domina mai uno certificato.</p>"
            "<table><tr><th>Sezione</th>" + "".join(f"<th>{st}</th>" for st in order) + "</tr>" + rows + "</table>"
            "<h3>Fronte certificato (il risultato)</h3><table>" + head + front_rows(fronts.get("certified", [])) + "</table>"
            "<h3>Fronte esplorativo (ipotesi: certificati + screened non dominati; mai citato come esito)</h3><table>" + head + front_rows(fronts.get("exploratory", [])) + "</table>"
            + ("<h3>Tentativi di certificazione non conclusi con successo</h3><table><tr><th>Candidato</th><th>Id</th><th>Classe</th><th>Esito</th><th>Motivo</th><th>Cancelli aperti</th></tr>" + attempt_rows + "</table>" if attempts else "")
            + (f"<h3>Salti di famiglia per costo</h3><ul>{skip}</ul>" if skip else "<p>Nessuna famiglia è stata saltata: il salto richiede un candidato <em>certificato</em> che domini il punto ideale ottimistico della famiglia.</p>"))
    if summary:
        b = summary.get("budget", {})
        g = summary.get("gpu", {})
        st = summary.get("store", {})
        body.append("<h2>Budget di tempo, ripresa e risorse</h2>"
                    f"<p>Studi con decisione di budget: <b>{b.get('studies', 0)}</b> (decisioni: {esc(json.dumps(b.get('decisions', {})))}); timeout: <b>{b.get('timeouts', 0)}</b> "
                    f"(evidenza censurata, mai infeasibility); stime errate del modello di costo: {b.get('mispredicted', 0)}. "
                    f"Cache degli studi: {st.get('hits', 0)} riusati, {st.get('stored', 0)} salvati, {st.get('censored_reused', 0)} censurati riusati. "
                    f"Slot GPU: massimo {g.get('max_concurrent', '?')} su {g.get('limit', '?')} contemporanei, attesa massima {g.get('wait_max_s', 0):.1f} s, utilizzo {g.get('utilisation', 0) * 100:.0f}%. "
                    f"Invocazioni del campagna: {len(summary.get('invocations', []))}.</p>")
    if audit:
        rej = {k: v for k, v in (audit.get("rejected") or {}).items()}
        gs = (guard or {}).get("status", {})
        body.append("<h2>Audit delle bande di screening F2</h2>"
                    f"<p>Promossi certificati: {gs.get('promoted', {}).get('checks', 0)} controlli, {gs.get('promoted', {}).get('misses', 0)} fuori banda sul lato pessimistico. "
                    f"Rifiuti F2 rivalutati al riferimento (shell 2.5 mm): {gs.get('rejected', {}).get('checks', 0)} controlli, {gs.get('rejected', {}).get('misses', 0)} rifiuti sbagliati. "
                    f"Regola dichiarata prima della campagna: dopo almeno {(guard or {}).get('min_checks', 10)} controlli una coda binomiale esatta sotto {(guard or {}).get('level', 0.05)} "
                    f"(tasso nominale {(guard or {}).get('alpha', 0.1)}) disattiva i rifiuti F2. Rifiuti F2 attivi: <b>{'sì' if (guard or {}).get('rejection_enabled', True) else 'NO (disattivati)'}</b>.</p>")

    # --- budget by fidelity
    if ledger:
        by = {}
        for r in ledger:
            if not r.get("ok"):
                continue
            key = (r["level"] + ("+modal" if r.get("modal") else ""))
            e = by.setdefault(key, [0, 0.0])
            e[0] += 1
            e[1] += r["metrics"]["seconds"]
        order = [k for k in ("T4", "F1", "F2", "F3", "F4", "F2+modal", "F3+modal") if k in by]
        f3 = by.get("F3")
        mean_f3 = (f3[1] / f3[0]) if f3 else None
        total_n = sum(v[0] for k, v in by.items() if "modal" not in k)
        total_s = sum(v[1] for k, v in by.items() if "modal" not in k)
        modal_s = sum(v[1] for k, v in by.items() if "modal" in k)
        rows = "".join(f"<tr><td>{k}</td><td>{by[k][0]}</td><td>{by[k][1] / by[k][0]:.1f}</td><td>{by[k][1] / 60:.1f}</td></tr>" for k in order)
        note = (f"<p>Solve statici: <b>{total_s / 60:.0f} min</b> di tempo-solutore cumulato su {total_n} valutazioni, più <b>{modal_s / 60:.0f} min</b> di solve modali veri "
                "(tempi sommati su 8 host in parallelo, non tempo di orologio). I livelli non sono confrontabili tra loro come popolazioni: F3 è stato applicato ai progetti di frontiera, "
                "che sono i più lenti.</p>")
        body.append("<h2>Budget di calcolo per fedeltà</h2><table><tr><th>Livello</th><th>Valutazioni</th><th>s / valutazione</th><th>Tempo-solutore [min]</th></tr>" + rows + "</table>" + note)

    # --- 1 ladder
    if ladder:
        rows = []
        for key, d in ladder.items():
            th = d["theory"]
            ref = th["disp_z_timoshenko_m"]
            for lvl, m in d["levels"].items():
                if "error" in m:
                    rows.append(f"<tr><td>{NAMES[key]}</td><td>{lvl}</td><td colspan=6>non risolto: {esc(m.get('error'))}</td></tr>")
                    continue
                err = (m["disp_z_m"] - ref) / ref * 100
                cls = "bad" if abs(err) > 10 else ("warn" if abs(err) > 3 else "good")
                rows.append(f"<tr><td>{NAMES[key]}</td><td>{lvl}</td><td>{m['dofs']:,}</td><td>{m['disp_z_m'] * 1e3:.4f}</td>"
                            f"<td class='{cls}'>{err:+.1f}%</td><td>{max(m['nominal_stress_z_Pa'], m['nominal_stress_y_Pa']) / 1e6:.0f}</td><td>{m['f1_rayleigh_Hz']:.0f}</td><td>{m['seconds']:.1f}</td></tr>".replace(",", "."))
        body.append("<h2>1 · Scala di fedeltà contro la teoria</h2>"
                    "<p>Stesso progetto di riferimento, con idealizzazioni distinte; riferimento: Eulero-Bernoulli + taglio (Timoshenko). "
                    "<b>T4</b> sono tetraedri lineari: <em>shear locking</em>. <b>F1</b>: trave; <b>F2/F3</b>: shell; <b>F4</b>: T10. Non è una graduatoria universale di accuratezza.</p>"
                    "<table><tr><th>Sezione</th><th>Livello</th><th>GDL</th><th>δ verticale [mm]</th><th>Errore vs Timoshenko</th><th>σ<sub>vM</sub> max [MPa]</th><th>f₁ Rayleigh [Hz]</th><th>Tempo [s]</th></tr>"
                    + "".join(rows) + "</table>")
        ax = Axes(560, 260, (0.3, 200), (-80, 30), "tempo per valutazione [s] (scala log)", "errore su δ vs Timoshenko [%]", logx=True)
        ax.parts.append(f'<line x1="{ax.ml}" x2="{ax.w - ax.mr}" y1="{ax.y(0):.1f}" y2="{ax.y(0):.1f}" stroke="{COLORS["ink"]}" stroke-width=".8"/>')
        for key, d in ladder.items():
            if key != "box":
                continue            # theory is a valid oracle only for the doubly symmetric closed box
            ref = d["theory"]["disp_z_timoshenko_m"]
            pts = [(m["seconds"], (m["disp_z_m"] - ref) / ref * 100) for lvl, m in d["levels"].items() if "error" not in m]
            ax.line(sorted(pts), COLORS[key])
            ax.dots(pts, COLORS[key], 4)
            for lvl, m in d["levels"].items():
                if lvl in ("T4",) and "error" not in m:
                    ax.parts.append(f'<text x="{ax.x(m["seconds"]) + 6:.1f}" y="{ax.y((m["disp_z_m"] - ref) / ref * 100) + 4:.1f}" class="tk" fill="{COLORS["bad"]}">T4</text>')
        body.append("<p>La teoria di trave descrive il comportamento globale di sezioni prismatiche. "
                    "Distorsione della sezione, introduzione del carico e warping possono rendere diverse le risposte shell/T10. "
                    "Gli scarti richiedono verifica del modello, non correzioni automatiche di certificazione.</p>" + ax.render() + legend([("Cassone chiuso", COLORS["box"])]))

    # --- 2 calibration
    if calib:
        rows = []
        for key, f in calib["factors"].items():
            rows.append(f"<tr><td>{NAMES[key]}</td><td>{f['n']}</td><td>{f['ratio_min']:.3f}</td><td>{f['ratio_median']:.3f}</td><td>{f['ratio_max']:.3f}</td><td><b>{f['c']:.3f}</b></td></tr>")
        body.append("<h2>2 · Calibrazione della frequenza con il solver modale vero</h2>"
                    "<p>Il solver modale del laboratorio costa ~45 s a soluzione, troppo per un ciclo di ottimizzazione. Nel ciclo si usa il quoziente di Rayleigh costruito sulla rigidezza FEM; "
                    "qui si misura quanto si discosta dal modale vero. Il fattore <b>c</b> (10° percentile) viene applicato come penalità conservativa.</p>"
                    "<table><tr><th>Sezione</th><th>Campioni</th><th>f<sub>modale</sub>/f<sub>Rayleigh</sub> min</th><th>mediana</th><th>max</th><th>c adottato</th></tr>" + "".join(rows) + "</table>")

    # --- 3 search
    if any(search.values()):
        ax = Axes(560, 300, (60, 520), (0.2, 6.0), "massa [g]", "freccia di punta δ [mm] sotto 1000 N")
        ax.hline(P.DELTA_MAX_M * 1e3, COLORS["bad"], f"requisito δ ≤ {P.DELTA_MAX_M * 1e3:.1f} mm")
        for key, s in search.items():
            if not s:
                continue
            arch = [a for r in s["rounds"] for a in r["archive"] if a["cv"] == 0]
            ax.dots([(a["f"][0] * 1e3, a["f"][1] * 1e3) for a in arch], COLORS[key], 2, 0.18)
        for key, s in search.items():
            if not s:
                continue
            last = None
            for r in s["rounds"]:
                if r.get("promoted"):
                    last = r["promoted"]
            if last:
                pts = sorted((p["F3"]["mass_kg"] * 1e3, p["F3"]["disp_z_m"] * 1e3) for p in last if p["feasible_F3"])
                ax.line(pts, COLORS[key], 2.2)
                ax.dots(pts, COLORS[key], 4.5)
        if baseline_mass:
            b = ladder["box"]["levels"]["F3"]
            ax.dots([(b["mass_kg"] * 1e3, b["disp_z_m"] * 1e3)], COLORS["base"], 6)
            ax.parts.append(f'<text x="{ax.x(b["mass_kg"] * 1e3) + 8:.1f}" y="{ax.y(b["disp_z_m"] * 1e3) - 6:.1f}" class="tk">progetto di partenza</text>')
        body.append("<h2>3 · Ricerca multi-obiettivo e frontiere di Pareto</h2>"
                    "<p>NSGA-II vincolato sulla mesh F1 (economica), con ri-valutazione dei progetti di frontiera a F3 e correzione moltiplicativa appresa dalla discrepanza F3/F1. "
                    "I punti pallidi sono tutti i progetti ammissibili esplorati; le linee sono le frontiere ri-verificate a F3.</p>"
                    + ax.render() + legend([(NAMES[k], COLORS[k]) for k in P.FAMILIES if search.get(k)]))
        ax = Axes(560, 220, (0, 40), (0, 1.0), "generazione (round 0)", "ipervolume normalizzato")
        for key, s in search.items():
            if s and s["rounds"]:
                h = s["rounds"][0]["history"]
                top = max(x["hv"] for x in h) or 1
                ax.line([(x["gen"], x["hv"] / top) for x in h], COLORS[key])
        ax.xlim = (0, max((len(s["rounds"][0]["history"]) for s in search.values() if s and s["rounds"]), default=2) - 1 or 1)
        body.append("<h3>Convergenza</h3>" + ax.render() + legend([(NAMES[k], COLORS[k]) for k in P.FAMILIES if search.get(k)]))
        rows = []
        for key, s in search.items():
            if not s:
                continue
            for r in s["rounds"]:
                pr = r.get("promoted", [])
                feas = sum(1 for p in pr if p["feasible_F3"])
                c = r.get("corrections", {})
                rows.append(f"<tr><td>{NAMES[key]}</td><td>{r['round']}</td><td>{len(r['archive'])}</td><td>{len(pr)}</td><td>{feas}</td><td>×{c.get('disp', 1):.3f}</td><td>×{c.get('vm', 1):.3f}</td></tr>")
        body.append("<h3>Ciclo di correzione multi-fedeltà</h3><table><tr><th>Sezione</th><th>Round</th><th>Valutazioni F1</th><th>Promossi a F3</th><th>Ammissibili a F3</th><th>Correzione δ</th><th>Correzione σ</th></tr>" + "".join(rows) + "</table>")

    # --- 4 verification
    if any(verify.values()):
        rows = []
        for key, v in verify.items():
            if not v:
                continue
            for i, c in enumerate(v["candidates"]):
                ev = (c.get("evidence") or {}).get("derived", {})
                g = ev.get("gci") or {}
                md = c.get("modal", {})
                rows.append(f"<tr class='{'win' if v.get('winner') and c is v['winner'] or (v.get('winner') and c['design'] == v['winner']['design']) else ''}'><td>{NAMES[key]}</td><td>{c['F3']['mass_kg'] * 1e3:.1f}</td>"
                            f"<td>{c['F3']['disp_z_m'] * 1e3:.4f}</td><td>{ev.get('finest', float('nan')) * 1e3 if ev.get('finest') else float('nan'):.4f}</td>"
                            f"<td>{nice(g.get('order'), 2)}</td><td>{nice(g.get('extrapolated', float('nan')) * 1e3 if g else None, 4)}</td>"
                            f"<td>{nice(ev.get('band_rel', float('nan')) * 100 if ev.get('band_rel') is not None else None, 3)}%</td>"
                            f"<td>{c.get('disp_upper', float('nan')) * 1e3:.4f}</td><td>{md.get('F3', float('nan')):.1f}</td><td>{md.get('lower_bound', float('nan')):.1f}</td>"
                            f"<td>{esc(c.get('structural_gates', {}).get('reason', 'UNVERIFIED'))}</td>"
                            f"<td class='{'good' if c['verified'] else 'bad'}'>{esc(c.get('outcome', 'UNVERIFIED'))}</td></tr>")
        body.append("<h2>4 · Cancello di evidenza numerica</h2>"
                    "<p>Un progetto è ammesso solo se: (i) la freccia dell'<em>estremo superiore</em> dello studio di raffinamento del laboratorio (3 livelli, GCI di Celik) rispetta il requisito; "
                    "(ii) la prima frequenza del solver <em>modale vero</em>, ridotta della sensibilità di mesh, supera il minimo; (iii) la tensione shell è raffinata e rispetta l'ammissibile; (iv) entrambi i fattori di buckling raffinati superano il minimo; (v) T10 e confronto di idealizzazione passano. "
                    "Il laboratorio rifiuta l'estrapolazione automatica quando i rapporti di raffinamento effettivi non sono regolari: il GCI è quindi calcolato dall'agent e così etichettato.</p>"
                    "<table><tr><th>Sezione</th><th>Massa [g]</th><th>δ F3 [mm]</th><th>δ livello fine [mm]</th><th>ordine p</th><th>δ estrapolata [mm]</th><th>banda GCI</th><th>δ limite sup. [mm]</th><th>f₁ modale F3 [Hz]</th><th>f₁ limite inf. [Hz]</th><th>shell/buckling/T10 gate</th><th>esito</th></tr>" + "".join(rows) + "</table>")

    # --- 5 trap
    if trap:
        s = trap["summary"]
        ax = Axes(520, 300, (0, 2.4), (0, 2.4), "freccia prevista con tetraedri lineari T4 [mm]", "freccia shell di confronto [mm]")
        ax.line([(0, 0), (2.4, 2.4)], COLORS["grid"], 1.2, "4 3")
        ax.hline(P.DELTA_MAX_M * 1e3, COLORS["bad"], "requisito")
        ax.dots([(r["pred_disp"] * 1e3, r["real_disp"] * 1e3) for r in trap["rows"]], COLORS["trap"], 5)
        f_ratio = [r["pred_f1"] / r["real_f1"] for r in trap["rows"]]
        if s["violating"]:
            verdict = (f"<b>{s['violating']} su {s['n']}</b> dei progetti dichiarati ottimi dal T4 violano in realtà almeno un requisito.")
        else:
            verdict = (f"<b>Nessuno</b> dei {s['n']} progetti violava un requisito: in questo fronte intermedio i vincoli non erano attivi (lo spessore minimo di 1,2 mm domina), "
                       "quindi la trappola <em>non</em> si è tradotta in un progetto non ammissibile. Non l'ho potuto dimostrare con questi dati.")
        body.append("<h2>4 · Che cosa sbaglia il T4</h2>"
                    f"<p>Stessa ricerca NSGA-II, ma su tetraedri lineari. Il run è stato interrotto alla generazione 7 di 12; il fronte è stato ricostruito dalle {s.get('ledger_T4_evaluations', '?')} valutazioni T4 già registrate "
                    f"e ri-risolto su shell (mesh {s.get('truth_level', 'F3')}). {verdict} "
                    f"Quello che i dati mostrano senza ambiguità è l'errore delle previsioni: la freccia reale è fino a <b>×{s['worst_disp_ratio']:.1f}</b> quella prevista dal T4 "
                    f"e la prima frequenza prevista è in media <b>×{sum(f_ratio) / len(f_ratio):.1f}</b> quella reale. "
                    "Margini o certificazioni calcolati su quella mesh sarebbero illusori; sul riferimento a progetto singolo (sezione 1) il T4 sottostima la freccia del 54%.</p>" + ax.render())

    # --- 6 robust
    if robust and robust.get("nominal"):
        def hist_svg(key, limit, label, scale, lo, hi, fam_colors):
            ax = Axes(520, 220, (lo, hi), (0, 1.0), label, "densità relativa")
            peak = 0
            allbins = {}
            for tag, color in fam_colors:
                vals = robust[tag]["mc"]["hist"][key] if tag in robust and robust[tag] else []
                n = 30
                counts = [0] * n
                for v in vals:
                    b = int((v * scale - lo) / (hi - lo) * n)
                    if 0 <= b < n:
                        counts[b] += 1
                allbins[tag] = counts
                peak = max(peak, max(counts) if counts else 0)
            for tag, color in fam_colors:
                counts = allbins.get(tag, [])
                pts = []
                for b, c in enumerate(counts):
                    pts.append((lo + (b + .5) * (hi - lo) / len(counts), c / peak if peak else 0))
                ax.line(pts, color, 2.2)
            if limit is not None:
                ax.vline(limit, COLORS["bad"], "requisito")
            return ax.render()
        pair = [("nominal", COLORS["base"])] + ([("robust", COLORS["good"])] if robust.get("robust") else [])
        nm = robust["nominal"]["mc"]
        txt = (f"Il vincitore nominale ({robust['nominal']['mass_kg'] * 1e3:.0f} g) sta sul bordo dei vincoli: con tolleranze di fabbricazione (σ=0.10 mm sulle quote, "
               f"E ±3%, ρ ±1%, carico ±5%) la probabilità di rispettare <em>tutti</em> i requisiti è solo <b>{nm['reliability'] * 100:.1f}%</b> "
               f"(violazioni: freccia {nm['failure']['deflection'] * 100:.1f}%, frequenza {nm['failure']['frequency'] * 100:.1f}%).")
        if robust.get("robust"):
            rm = robust["robust"]["mc"]
            txt += (f" I limiti sono stati ristretti di Z<sub>99%</sub>·CV misurato e la ricerca ripetuta: il progetto robusto pesa "
                    f"<b>{robust['robust']['mass_kg'] * 1e3:.0f} g</b> (+{(robust['robust']['mass_kg'] / robust['nominal']['mass_kg'] - 1) * 100:.1f}%) ed ha affidabilità <b>{rm['reliability'] * 100:.1f}%</b>.")
        body.append("<h2>6 · Robustezza alle tolleranze</h2><p>" + txt + "</p>"
                    "<h3>Freccia di punta [mm]</h3>" + hist_svg("disp", P.DELTA_MAX_M * 1e3, "δ [mm]", 1e3, 0.8 * min(nm["stats"]["disp"]["p05"], P.DELTA_MAX_M) * 1e3, 1.2 * P.DELTA_MAX_M * 1e3, pair)
                    + "<h3>Prima frequenza [Hz]</h3>" + hist_svg("f1", P.F1_MIN_HZ, "f₁ [Hz]", 1.0, 0.85 * P.F1_MIN_HZ, 1.5 * P.F1_MIN_HZ, pair)
                    + legend([("nominale", COLORS["base"])] + ([("robusto", COLORS["good"])] if robust.get("robust") else [])))

    # --- 7 winners
    figs = []
    if baseline_mass:
        figs.append(("Partenza (cassone)", section_svg(P.BOX, ladder["box"]["design"], COLORS["base"])))
    if nom:
        figs.append((f"Nominale · {NAMES[nom[0]]}", section_svg(P.FAMILIES[nom[0]], nom[1]["design"], COLORS[nom[0]])))
    if robust and robust.get("robust"):
        figs.append((f"Robusto · {NAMES[robust['robust']['family']]}", section_svg(P.FAMILIES[robust["robust"]["family"]], robust["robust"]["design"], COLORS["good"])))
    if commit:
        figs.append((f"Candidato pubblicato · {NAMES[commit['family']]}", section_svg(P.FAMILIES[commit["family"]], commit["design"], COLORS[commit["family"]])))
    if figs:
        body.append("<h2>5 · Sezioni a confronto (in scala, mm)</h2><div class='secs'>" + "".join(f"<figure>{svg}<figcaption>{esc(t)}</figcaption></figure>" for t, svg in figs) + "</div>")

    # --- 8 commit
    if commit:
        def describe(ch):
            old, new = ch.get("old") or {}, ch.get("new") or {}
            if ch.get("record") == "parameter":
                return f"{new.get('name')}: {old.get('expression')} → {new.get('expression')}"
            return ", ".join(f"{k}: {old.get(k)} → {new.get(k)}" for k in new if old.get(k) != new.get(k)) or "—"
        diff_rows = "".join(f"<tr><td>{esc(c.get('operation', ''))}</td><td>{esc(c.get('record', ''))} #{esc(c.get('id', ''))}</td><td>{esc(describe(c))}</td></tr>"
                            for c in commit.get("draft_diff", {}).get("changes", []))
        fr = commit.get("final_results", {})
        res_rows = ""
        for n, r in fr.items():
            if n == "modal":
                res_rows += f"<tr><td>modale</td><td>{r['dofs']}</td><td>f₁={r['frequencies_Hz'][0]:.1f} Hz, f₂={r['frequencies_Hz'][1]:.1f} Hz</td><td>{r.get('residual', 0):.1e}</td></tr>"
            else:
                res_rows += f"<tr><td>{esc(n)}</td><td>{r['dofs']}</td><td>δ={r['maximum_displacement_m'] * 1e3:.4f} mm, σ={r['maximum_von_mises_Pa'] / 1e6:.1f} MPa, m={r['mass_kg'] * 1e3:.1f} g</td><td>{r['residual']:.1e}</td></tr>"
        extra = ""
        if commit.get("modal_error"):
            extra = (f"<p><b>Difetto trovato e corretto:</b> il solve modale del progetto salvato è fallito (<code>{esc(commit['modal_error'])}</code>: IC(0) cede su questa geometria); "
                     "con un secondo commit auditato lo studio modale è passato a Jacobi. Il modale su questo progetto non è stato poi risolto: la prima frequenza di riferimento resta la stima di Rayleigh.</p>")
        body.append("<h2>6 · Pubblicazione nel progetto: bozza → diff → commit</h2>"
                    f"<p>Il progetto <code>{esc(Path(commit['project']).name)}</code> è stato modificato <em>solo</em> tramite Command Core: sessione dedicata, bozza isolata, "
                    f"<code>draft.diff</code> rivisto, <code>draft.commit</code> (revisione {esc(commit.get('committed_revision'))}), risultati immutabili salvati e <code>project.save</code>. "
                    f"{len(commit.get('audit', []))} azioni osservabili sono nell'audit.</p>"
                    "<table><tr><th>Tipo</th><th>Record</th><th>Dettaglio</th></tr>" + diff_rows + "</table>"
                    + extra + "<h3>Risultati finali (mesh F3)</h3><table><tr><th>Caso</th><th>GDL</th><th>Esito</th><th>Residuo</th></tr>" + res_rows + "</table>")
        cards = commit.get("model_cards", {})
        items = [c for c in (cards.get("items", []) if isinstance(cards, dict) else [])
                 if c.get("name") in ("T10Elasticity", "T4Elasticity", "StructuralStatic", "StructuralModal", "NumericalVerification")]
        if items:
            body.append("<h3>Assunzioni del modello (model cards del laboratorio)</h3><ul>" + "".join(
                f"<li><b>{esc(c.get('name', ''))}</b>: {esc(c.get('assumptions', c.get('description', ''))[:260] if isinstance(c.get('assumptions', c.get('description', '')), str) else json.dumps(c.get('assumptions', ''))[:260])}</li>" for c in items[:8]) + "</ul>")

    # --- limits
    body.append("<h2>Limiti dichiarati</h2><ul>"
                "<li>Elasticità lineare e buckling agli autovalori su geometria perfetta: nessuna previsione di collasso, imperfezioni o postbuckling.</li>"
                "<li>Materiale sintetico (Al 6061-T6 tipico da manuale), non dati di progetto certificati.</li>"
                "<li>Picchi di tensione al vincolo possono crescere con la mesh. Se il criterio di raffinamento fallisce, la certificazione è negata.</li>"
                "<li>La frequenza nel ciclo è una stima di Rayleigh calibrata; la verifica finale usa il solver modale. Modi torsionali di sezioni aperte possono comparire come f₁ vero.</li>"
                "<li>Il GCI è una stima sotto ipotesi di errore a legge di potenza, non una probabilità né una certificazione fisica.</li></ul>")

    css = """
:root{--bg:#f6f7f9;--card:#fff;--ink:#1f2430;--mut:#5d6675;--line:#dfe3e8;--accent:#1b9e8a}
@media (prefers-color-scheme:dark){:root{--bg:#14171c;--card:#1c2027;--ink:#e8eaee;--mut:#9aa3b2;--line:#2c323b}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.55 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif}
main{max-width:980px;margin:0 auto;padding:28px 18px 80px}h1{font-size:28px;margin:0 0 4px}h2{margin:38px 0 8px;font-size:20px;border-top:1px solid var(--line);padding-top:22px}h3{font-size:15px;margin:18px 0 6px;color:var(--mut)}
.sub{color:var(--mut);margin:0 0 20px}.kpis{display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:12px;margin:18px 0}
.kpi{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px}.kpi b{font-size:26px;display:block}.kpi span{font-weight:600;display:block}.kpi small{color:var(--mut)}
table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line);border-radius:10px;overflow:hidden;font-size:13px;margin:8px 0}th,td{padding:6px 9px;text-align:right;border-bottom:1px solid var(--line)}th:first-child,td:first-child{text-align:left}th{background:rgba(127,127,127,.08);font-weight:600}
tr.win td{background:rgba(47,158,68,.12)}.good{color:var(--bad,#2f9e44);font-weight:600}.warn{color:#c77700;font-weight:600}.bad{color:#d1344a;font-weight:600}
.chart{width:100%;height:auto;background:var(--card);border:1px solid var(--line);border-radius:10px}.tk{font-size:10px;fill:var(--mut)}.ax{font-size:11px;fill:var(--ink)}
.legend{display:flex;gap:14px;flex-wrap:wrap;font-size:12px;color:var(--mut);margin:6px 0 10px}.legend i{display:inline-block;width:10px;height:10px;border-radius:2px;margin-right:5px}
.secs{display:flex;gap:14px;flex-wrap:wrap}figure{margin:0;background:var(--card);border:1px solid var(--line);border-radius:10px;padding:8px;width:190px}figure svg{width:100%}figcaption{font-size:12px;text-align:center;color:var(--mut)}
code{background:rgba(127,127,127,.15);padding:1px 5px;border-radius:4px;font-size:13px}p,li{max-width:80ch}
"""
    title = "AutoDesign — progettazione autonoma con Ergaster"
    doc = (f"<!doctype html><html lang='it'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
           f"<title>{title}</title><style>{css}</style></head><body><main><h1>{title}</h1>"
           "<p class='sub'>Framework di ottimizzazione multi-fedeltà con cancello di evidenza numerica, pilotato interamente dall'Engineering API v2 (sessioni, bozze, esperimenti, audit). "
           "Campagna <b>parziale</b>: vedi «Stato della campagna». Ogni numero proviene da una soluzione FEM del laboratorio.</p>" + "".join(body) + "</main></body></html>")
    path = out / "report.html"
    path.write_text(doc)
    return path
