"""Parti degli edifici per il calcolo del colpo (design/13): muri, tetto, solai e struttura portante di ogni tipo di
edificio di buildings.py, più il profilo a spigoli vivi della variante intatta per il riquadro a raggi X. Come per i
mezzi è una meccanica di gioco con valori inventati: quanto regge un muro qui non è una misura di edifici veri.

Le scatole sono in coordinate dell'ingombro vero del modello: x da 0 a 1 sul lato lungo, y da −0,5 a 0,5, z da 0
(suolo) a 1 (colmo). In gioco ogni edificio è scalato alle sue misure: le parti si scalano con lui.

Ruoli: muro, tetto, solaio (interno), portante (interna o no: se cede, l'edificio crolla). Protezione come per i
mezzi: 0 telo o vetro, 1 lamiera o tegole, 2 muratura, 3 cemento armato o muratura massiccia.

Scrive game/Melchior/Content/Modelli/parti_edifici.json e, in PEZZI, la variante intatta di ogni edificio divisa nei
pezzi delle sue parti esterne (un muro, il tetto…), più il «resto» e gli «interni»: in gioco un edificio colpito perde
il pezzo della parte messa fuori uso e da lì si vede dentro. Ogni pezzo ha anche le facce interne (materiale Interno,
scuro); anche le parti interne (solai, vani scala, capriate) hanno il loro pezzo, e «interni» è il pavimento, che resta sempre.

Uso: python3 -I building_parts.py"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import buildings
from parts import profilo, pezzi
from mesh import Mesh

GIOCO = 1.1
CAMPATA = 5.0
PEZZI = '/media/randolph/Data/Melchior-dati/modelli/edifici_parti'
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'game', 'Melchior', 'Content', 'Modelli', 'parti_edifici.json')


def p(nome, ruolo, prot, punti, x, y, z, interna=False):
    return {'nome': nome, 'ruolo': ruolo, 'protezione': prot, 'punti': punti, 'x': x, 'y': y, 'z': z, 'interna': interna}


def muri(top, prot, lunghi, corti, s=0.06, sx=0.03):
    """Quattro muri perimetrali fino alla frazione di altezza «top»; s e sx sono gli spessori sui due assi."""
    return [p('muro sud', 'muro', prot, lunghi, (0, 1), (-0.5, -0.5 + s), (0, top)), p('muro nord', 'muro', prot, lunghi, (0, 1), (0.5 - s, 0.5), (0, top)),
            p('muro ovest', 'muro', prot, corti, (0, sx), (-0.5, 0.5), (0, top)), p('muro est', 'muro', prot, corti, (1 - sx, 1), (-0.5, 0.5), (0, top))]


def condominio(piani):
    h = piani * 3.0 + 1.0 + 3.0          # compreso il locale macchine sul tetto
    parti = muri((piani * 3.0 + 1.0) / h, 2, 900, 380, s=0.04, sx=0.01)
    parti.append(p('copertura', 'tetto', 2, 500, (0, 1), (-0.5, 0.5), ((piani * 3.0 + 0.6) / h, (piani * 3.0 + 1.6) / h)))
    for f in range(1, piani):
        parti.append(p(f'solaio del {f}° piano', 'solaio', 2, 420, (0.01, 0.99), (-0.46, 0.46), ((1.0 + f * 3.0 - 0.15) / h, (1.0 + f * 3.0 + 0.15) / h), True))
    parti.append(p('vani scala', 'portante', 3, 1400, (0.02, 0.98), (-0.09, 0.09), (0, (piani * 3.0 + 1.0) / h), True))
    return parti


PARTI = {
    'Casa_0': muri(0.52, 2, 260, 200) + [p('tetto', 'tetto', 1, 180, (0, 1), (-0.5, 0.5), (0.52, 1.0)), p('solaio della soffitta', 'solaio', 1, 160, (0.03, 0.97), (-0.44, 0.44), (0.47, 0.52), True)],
    'Casa_1': muri(0.58, 2, 260, 200) + [p('tetto', 'tetto', 1, 180, (0, 1), (-0.5, 0.5), (0.58, 1.0)), p('solaio della soffitta', 'solaio', 1, 160, (0.03, 0.97), (-0.44, 0.44), (0.53, 0.58), True)],
    'Casa_2': muri(0.52, 2, 260, 200, sx=0.025) + [p('tetto', 'tetto', 1, 180, (0, 0.78), (-0.5, 0.5), (0.52, 1.0)), p('annesso', 'muro', 1, 120, (0.78, 1.0), (-0.3, 0.3), (0, 0.42)),
                                                    p('solaio della soffitta', 'solaio', 1, 160, (0.03, 0.75), (-0.44, 0.44), (0.47, 0.52), True)],
    'Stalla': muri(0.6, 2, 520, 240, s=0.05, sx=0.01) + [p('tetto', 'tetto', 1, 420, (0, 1), (-0.5, 0.5), (0.6, 1.0)), p('capriate', 'portante', 2, 520, (0.02, 0.98), (-0.44, 0.44), (0.52, 0.62), True)],
    'Condominio_5': condominio(5),
    'Condominio_9': condominio(9),
    'Capannone': muri(0.82, 1, 520, 300, s=0.02, sx=0.01) + [p('copertura', 'tetto', 1, 520, (0, 1), (-0.5, 0.5), (0.82, 1.0)),
                                                             p('pilastri e travi', 'portante', 3, 1100, (0.02, 0.98), (-0.46, 0.46), (0.74, 0.82), True)],
    'Hangar': [p('volta', 'tetto', 1, 520, (0, 1), (-0.5, 0.5), (0.25, 1.0)), p('fianco sud', 'muro', 1, 260, (0, 1), (-0.5, -0.44), (0, 0.25)),
               p('fianco nord', 'muro', 1, 260, (0, 1), (0.44, 0.5), (0, 0.25)), p('centine', 'portante', 2, 620, (0.02, 0.98), (-0.42, 0.42), (0.80, 0.92), True)],
    'Chiesa': muri(0.45, 3, 520, 380, s=0.07, sx=0.04) + [p('tetto', 'tetto', 1, 300, (0, 1), (-0.5, 0.5), (0.45, 0.68)), p('cupola', 'tetto', 1, 160, (0.3, 0.7), (-0.3, 0.3), (0.68, 1.0)),
                                                          p('archi e pilastri', 'portante', 3, 900, (0.08, 0.92), (-0.30, 0.30), (0.30, 0.45), True)],
    'Campanile': [p('canna', 'portante', 3, 900, (0, 1), (-0.5, 0.5), (0, 0.62)), p('cella campanaria', 'muro', 2, 300, (0.05, 0.95), (-0.45, 0.45), (0.62, 0.80)),
                  p('cuspide', 'tetto', 1, 140, (0.1, 0.9), (-0.4, 0.4), (0.80, 1.0))],
    'Silos': [p('fusto', 'portante', 1, 480, (0, 1), (-0.5, 0.5), (0.12, 0.82)), p('tramoggia e gambe', 'portante', 2, 320, (0.1, 0.9), (-0.4, 0.4), (0, 0.12)),
              p('tetto', 'tetto', 1, 120, (0, 1), (-0.5, 0.5), (0.82, 1.0))],
    'Ciminiera': [p('canna, parte bassa', 'portante', 3, 1200, (0, 1), (-0.5, 0.5), (0, 0.5)), p('canna, parte alta', 'muro', 2, 600, (0.1, 0.9), (-0.4, 0.4), (0.5, 1.0))],
}
PROTETTI = {'Chiesa', 'Campanile'}   # luoghi di culto: colpirli è sempre una violazione delle regole d'ingaggio


def campate(parti, size):
    """Divide muri e tetti esterni in campate lungo il lato lungo (una ogni CAMPATA metri circa, al più 8), e i tetti
    anche in due falde: così cede il tratto colpito, non il muro o il tetto intero. I punti si dividono fra le campate.
    Restituisce le parti nuove e i tagli (asse, frazione) da fare nella mesh."""
    out, tagli = [], set()
    for q in parti:
        if q['interna'] or q['ruolo'] not in ('muro', 'tetto'):
            out.append(q)
            continue
        lx, ly = (q['x'][1] - q['x'][0]) * size[0], (q['y'][1] - q['y'][0]) * size[1]
        asse = 'x' if lx >= ly else 'y'
        n = int(np.clip(round(max(lx, ly) / CAMPATA), 1, 8))
        falde = 2 if q['ruolo'] == 'tetto' and min(lx, ly) >= 5.0 else 1
        if n * falde == 1:
            out.append(q)
            continue
        altro = 'y' if asse == 'x' else 'x'
        a0, a1 = q[asse]
        b0, b1 = q[altro]
        for f in range(falde):
            for k in range(n):
                r = dict(q)
                r[asse] = (a0 + (a1 - a0) * k / n, a0 + (a1 - a0) * (k + 1) / n)
                r[altro] = (b0 + (b1 - b0) * f / falde, b0 + (b1 - b0) * (f + 1) / falde)
                r['punti'] = max(20, round(q['punti'] / (n * falde)))
                nome = q['nome']
                if falde > 1:
                    lato = (('sud', 'nord') if altro == 'y' else ('ovest', 'est'))[f]
                    nome += f', falda {lato}'
                if n > 1:
                    nome += f', campata {k + 1}'
                r['nome'] = nome
                out.append(r)
                if k:
                    tagli.add((asse, round(r[asse][0], 6)))
            if f:
                tagli.add((altro, round(b0 + (b1 - b0) * f / falde, 6)))
    return out, sorted(tagli)


def taglia(m, asse, v):
    """Taglia tutti i triangoli della mesh lungo il piano «asse = v» (le normali si interpolano): dopo il taglio ogni
    triangolo sta da una parte sola, e può andare alla sua campata."""
    out = Mesh()
    for mat, (P, N, I) in m.sections.items():
        if not I:
            continue
        V, Nn = np.concatenate(P), np.concatenate(N)
        Pp, Np, Ip = out._sec(mat)
        base = 0

        def tri(pts, nrm):
            nonlocal base
            a = np.array(pts)
            if np.linalg.norm(np.cross(a[1] - a[0], a[2] - a[0])) < 1e-9:
                return
            Pp.append(a)
            Np.append(np.array(nrm))
            Ip.append((base, base + 1, base + 2))
            base += 3

        for ia, ib, ic in I:
            pts, nrm = [V[ia], V[ib], V[ic]], [Nn[ia], Nn[ib], Nn[ic]]
            d = [float(q[asse] - v) for q in pts]
            if min(d) >= -1e-6 or max(d) <= 1e-6:
                tri(pts, nrm)
                continue
            # Poligono da ciascun lato del piano, poi a ventaglio.
            for segno in (1, -1):
                poly_p, poly_n = [], []
                for i in range(3):
                    j = (i + 1) % 3
                    if d[i] * segno >= 0:
                        poly_p.append(pts[i]); poly_n.append(nrm[i])
                    if d[i] * d[j] < 0:
                        t = d[i] / (d[i] - d[j])
                        poly_p.append(pts[i] + (pts[j] - pts[i]) * t); poly_n.append(nrm[i] + (nrm[j] - nrm[i]) * t)
                for k in range(1, len(poly_p) - 1):
                    tri([poly_p[0], poly_p[k], poly_p[k + 1]], [poly_n[0], poly_n[k], poly_n[k + 1]])
    return out


def doppia_faccia(m):
    """Aggiunge a un pezzo le sue facce viste da dentro, scure: tolto un muro, gli altri non devono sparire."""
    dentro = Mesh()
    for mat, (P, N, I) in m.sections.items():
        if not I:
            continue
        V = np.concatenate(P)
        Pp, Np, Ip = dentro._sec('Interno')
        for a, b, c in I:
            n = np.cross(V[c] - V[a], V[b] - V[a])
            n /= max(np.linalg.norm(n), 1e-12)
            base = sum(len(x) for x in Pp)
            Pp.append(np.array([V[a], V[c], V[b]]) + n * 0.02)   # due centimetri dentro: niente sfarfallio con la faccia esterna
            Np.append(np.tile(n, (3, 1)))
            Ip.append((base, base + 1, base + 2))
    m.merge(dentro)
    return m


def pavimento(lo, hi):
    """Il pavimento: quello che resta sempre, visto da un muro o da un tetto sfondato."""
    m = Mesh()
    size = hi - lo
    m.box('Interno', (size[0] * 0.96, size[1] * 0.92, 0.08), center=((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2] + 0.06))
    return m


def interna(q):
    """Il pezzo di una parte interna (solaio, vani scala, capriate): la sua scatola, scura. Sparisce quando la parte cede."""
    m = Mesh()
    m.box('Interno', tuple(2 * h for h in q['mezze']), center=tuple(q['centro']))
    return m


def intatti():
    """Le varianti intatte esattamente come le scrive buildings.main (stessa sequenza di numeri casuali)."""
    rng = np.random.default_rng(2718)
    out = {}
    for kind, (nominal, models) in buildings.MODELS.items():
        for name, fn in models.items():
            m = fn(rng)[0]
            if name.endswith('_intatto'):
                out[name[:-8]] = m
    return out


def build():
    out, errori = {}, []
    nomi = {n for _, (_, models) in buildings.MODELS.items() for n in models}
    veri = intatti()
    os.makedirs(PEZZI, exist_ok=True)
    for f in os.listdir(PEZZI):
        if f.endswith('.glb'):
            os.remove(os.path.join(PEZZI, f))
    for base, parti in PARTI.items():
        tipo = next(k for k, (_, models) in buildings.MODELS.items() if f'{base}_intatto' in models)
        nominale = buildings.MODELS[tipo][0]
        m = buildings.MODELS[tipo][1][f'{base}_intatto'](np.random.default_rng(2718))[0]
        lo, hi = m.bounds()
        size = hi - lo
        parti, tagli = campate(parti, size)
        righe = []
        for q in parti:
            (x0, x1), (y0, y1), (z0, z1) = q['x'], q['y'], q['z']
            if not (0 <= x0 < x1 <= 1 and -0.5 <= y0 < y1 <= 0.5 and 0 <= z0 < z1 <= 1) or q['ruolo'] not in ('muro', 'tetto', 'solaio', 'portante'):
                errori.append(f'{base}: «{q["nome"]}» fuori dall\'ingombro o con ruolo non valido')
            righe.append({'nome': q['nome'], 'ruolo': q['ruolo'], 'protezione': q['protezione'], 'punti': q['punti'], 'interna': q['interna'], 'pezzo': False,
                          'centro': [round(float(lo[0] + (x0 + x1) / 2 * size[0]), 3), round(float(lo[1] + (y0 + y1 + 1) / 2 * size[1]), 3), round(float(lo[2] + (z0 + z1) / 2 * size[2]), 3)],
                          'mezze': [round(float((x1 - x0) / 2 * size[0]), 3), round(float((y1 - y0) / 2 * size[1]), 3), round(float((z1 - z0) / 2 * size[2]), 3)]})
        if not any(q['ruolo'] == 'portante' for q in parti) and not sum(q['ruolo'] == 'muro' for q in parti) >= 2:
            errori.append(f'{base}: servono una parte portante o almeno due muri')
        # Pezzi: dalla mesh vera del modello importato; le scatole delle parti sono nelle stesse coordinate.
        vero = veri[base]
        for asse, fr in tagli:
            vero = taglia(vero, 0 if asse == 'x' else 1, float(lo[0] + fr * size[0]) if asse == 'x' else float(lo[1] + (fr + 0.5) * size[1]))
        # I muri veri stanno spesso più dentro dell'ingombro (gronde, balconi): per assegnare i triangoli la scatola di
        # un muro si ispessisce di GIOCO metri sul suo asse sottile. Il calcolo del colpo usa le scatole vere.
        larghe = []
        for r in righe:
            r2 = dict(r, mezze=list(r['mezze']))
            if r['ruolo'] == 'muro' and not r['interna']:
                r2['mezze'][0 if r['mezze'][0] < r['mezze'][1] else 1] += GIOCO
            if r['nome'] == 'annesso':
                r2['mezze'][2] += 1.2   # con il suo tettuccio
            larghe.append(r2)
        divisi = pezzi(vero, larghe)
        tri_resto = divisi[-1].triangles() if -1 in divisi else 0
        for k, pm in divisi.items():
            doppia_faccia(pm).write_glb(f'{PEZZI}/{base}__{"resto" if k < 0 else k}.glb', f'{base}__{"resto" if k < 0 else k}')
        for i, r in enumerate(righe):
            r['pezzo'] = i in divisi
            if not r['interna'] and not r['pezzo']:
                errori.append(f'{base}: «{r["nome"]}» è esterna ma non ha geometria')
            if r['interna']:
                interna(r).write_glb(f'{PEZZI}/{base}__{i}.glb', f'{base}__{i}')
                r['pezzo'] = True
        pavimento(lo, hi).write_glb(f'{PEZZI}/{base}__interni.glb', f'{base}__interni')
        spigoli = profilo(m)
        if len(spigoli) > 2600:   # facciate con centinaia di finestre: restano gli spigoli più lunghi
            spigoli = sorted(spigoli, key=lambda s: -((s[0] - s[3]) ** 2 + (s[1] - s[4]) ** 2 + (s[2] - s[5]) ** 2))[:2600]
        out[base] = {'tipo': 'struttura', 'resto': -1 in divisi, 'pezzi': True, 'ingombro': [round(float(v), 3) for v in size], 'centro': [round(float(lo[0] + hi[0]) / 2, 3), round(float(lo[1] + hi[1]) / 2, 3)],
                     'base': round(float(lo[2]), 3), 'nominale': list(nominale), 'protetto': base in PROTETTI,
                     'danneggiato': f'{base}_danneggiato' in nomi, 'crollato': f'{base}_crollato' in nomi, 'parti': righe, 'spigoli': [c for s in spigoli for c in s]}
        print(f'{base}: {size[0]:.1f} × {size[1]:.1f} × {size[2]:.1f} m, {len(righe)} parti, {sum(q["punti"] for q in parti)} punti, profilo di {len(spigoli)} spigoli, {sum(1 for k in divisi if k >= 0)} pezzi, al resto {100 * tri_resto // max(vero.triangles(), 1)} % dei triangoli'
              f'{", protetto" if base in PROTETTI else ""}')
    for n in nomi:
        if n.endswith('_intatto') and n[:-8] not in PARTI:
            errori.append(f'{n}: modello senza parti')
    json.dump(out, open(OUT, 'w'), ensure_ascii=False, separators=(',', ':'))
    for e in errori:
        print('ERRORE ' + e)
    return not errori


if __name__ == '__main__':
    sys.exit(0 if build() else 1)
