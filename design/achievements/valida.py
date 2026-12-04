"""Valida i cataloghi: id unici, statistiche e prerequisiti esistenti, testi IT/EN presenti, nessun termine reale."""
import csv, re, sys, collections
# La lista dei termini reali da evitare (CATS = {categoria: espressione regolare}) sta in termini_reali.py, tenuto fuori
# dal repository: se manca, quel controllo si salta e lo si dice.
import os
CATS = {}
if os.path.exists('termini_reali.py'):
    ns = {}
    exec(open('termini_reali.py', encoding='utf-8').read(), ns)
    CATS = ns['CATS']
else:
    print('avviso: termini_reali.py non trovato, controllo dei termini reali saltato')
stats = list(csv.DictReader(open('statistiche.csv')))
achs = list(csv.DictReader(open('achievements.csv')))
err = []
sid = [s['id'] for s in stats]; aid = [a['id'] for a in achs]
err += [f'statistica duplicata {k}' for k, v in collections.Counter(sid).items() if v > 1]
err += [f'achievement duplicato {k}' for k, v in collections.Counter(aid).items() if v > 1]
for a in achs:
    for st in re.findall(r'Stat\.[A-Za-z.]+', a['condizione']):
        if st not in sid: err.append(f"{a['id']}: statistica inesistente {st}")
    if a['prerequisito'] and a['prerequisito'] not in aid: err.append(f"{a['id']}: prerequisito inesistente")
    for f in ('titolo_it', 'titolo_en', 'desc_it', 'desc_en'):
        if not a[f].strip(): err.append(f"{a['id']}: manca {f}")
    for c, r in CATS.items():
        for f in ('titolo_it', 'titolo_en', 'desc_it', 'desc_en', 'condizione', 'ricompensa'):
            m = re.search(r, a[f], re.I)
            if m: err.append(f"{a['id']}: termine reale '{m.group(0)}' in {f}")
for s in stats:
    for f in ('nome_it', 'nome_en', 'desc_it', 'desc_en'):
        if not s[f].strip(): err.append(f"{s['id']}: manca {f}")
tit_it = collections.Counter(a['titolo_it'] for a in achs); tit_en = collections.Counter(a['titolo_en'] for a in achs)
err += [f'titolo IT ripetuto: {k}' for k, v in tit_it.items() if v > 1] + [f'titolo EN ripetuto: {k}' for k, v in tit_en.items() if v > 1]
print('statistiche', len(stats), '| achievements', len(achs), '| punti totali', sum(int(a['punti']) for a in achs), '| nascosti', sum(a['nascosto'] == '1' for a in achs))
print('per categoria:', dict(collections.Counter(a['categoria'] for a in achs)))
print('per rarità:', dict(collections.Counter(a['rarita'] for a in achs)))
print('ERRORI:', len(err)); [print(' -', e) for e in err[:40]]
