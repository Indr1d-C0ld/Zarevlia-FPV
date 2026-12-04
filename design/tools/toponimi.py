"""Verifica toponimi inventati contro GeoNames (allCountries.txt).
  python3 -I toponimi.py index <allCountries.txt> <outdir>   -> costruisce gli indici normalizzati
  python3 -I toponimi.py check <outdir> <file_nomi>          -> esito per ogni nome
Un nome è scartato se la sua forma normalizzata coincide con qualunque nome/alternativo GeoNames,
oppure se dista 1 modifica da una località abitata (>=500 ab.) dell'Europa orientale/ex URSS o da un fiume/lago/bacino lì."""
import sys, os, re, unicodedata
CYR = dict(zip('абвгґдеєжзиіїйклмнопрстуфхцчшщъыьэюяё', ['a','b','v','h','g','d','e','ie','zh','z','y','i','i','i','k','l','m','n','o','p','r','s','t','u','f','kh','ts','ch','sh','shch','','y','','e','iu','ia','e']))
EAST = set('UA RU BY PL MD RO SK CZ HU BG RS LT LV EE GE AM AZ KZ HR SI BA ME MK AL TR'.split())
def fold(s):
    s = s.lower()
    s = ''.join(CYR.get(c, c) for c in s)
    s = unicodedata.normalize('NFKD', s); s = ''.join(c for c in s if not unicodedata.combining(c))
    s = re.sub(r"[^a-z]", '', s)
    for a, b in [('shch','sh'),('sch','sh'),('tsch','ch'),('tch','ch'),('cz','ch'),('sz','sh'),('rz','zh'),('kh','h'),('ch','C'),('sh','S'),('zh','Z'),
                 ('ts','c'),('tz','c'),('g','h'),('w','v'),('x','ks'),('q','k'),('ph','f'),('y','i'),('j','i'),('ie','e'),('ye','e'),('ia','a'),('ya','a'),('iu','u'),('yu','u'),('ou','u')]:
        s = s.replace(a, b)
    s = re.sub(r'(.)\1+', r'\1', s)                       # doppie
    s = re.sub(r'(ovo|ove|evo|eve|ovi)$', 'ov', s)       # -ovo/-ove
    s = re.sub(r'(ino|ine|ina|in|ini)$', 'in', s)       # -ino/-yne
    s = re.sub(r'(ovka|evka|ivka|ifka)$', 'vka', s)     # -ovka/-ivka
    s = re.sub(r'(skoe|skoie|skie|ske|ska|ski|sk)$', 'sk', s)
    s = re.sub(r'(ets|ec|ic|its)$', 'ec', s)
    return s
def build(src, out):
    allk, near = set(), set()
    with open(src, encoding='utf-8') as f:
        for n, line in enumerate(f):
            c = line.rstrip('\n').split('\t')
            names = {c[1], c[2], *c[3].split(',')} if c[3] else {c[1], c[2]}
            keys = {fold(x) for x in names if x}
            keys.discard('')
            allk |= keys
            if c[8] in EAST and ((c[6] == 'P' and int(c[14] or 0) >= 500) or c[6] == 'H' and c[7] in ('STM','LK','RSV','LKN','STMI')) :
                near |= keys
            if n % 2_000_000 == 0: print(n, len(allk), file=sys.stderr)
    open(os.path.join(out,'folded_all.txt'),'w').write('\n'.join(sorted(allk)))
    open(os.path.join(out,'folded_near.txt'),'w').write('\n'.join(sorted(near)))
    print('chiavi totali', len(allk), 'chiavi per somiglianza', len(near))
def edits1(w):
    L = 'abcdefhiklmnoprstuvzCSZ'
    sp = [(w[:i], w[i:]) for i in range(len(w)+1)]
    return {a+b[1:] for a,b in sp if b} | {a+b[1]+b[0]+b[2:] for a,b in sp if len(b)>1} | {a+c+b[1:] for a,b in sp if b for c in L} | {a+c+b for a,b in sp for c in L}
def check(idx, namesfile):
    allk = set(open(os.path.join(idx,'folded_all.txt')).read().split('\n'))
    near = set(open(os.path.join(idx,'folded_near.txt')).read().split('\n'))
    for name in [l.strip() for l in open(namesfile) if l.strip() and not l.startswith('#')]:
        k = fold(name)
        if k in allk: print(f'SCARTATO\t{name}\tesiste (forma {k})'); continue
        hit = sorted(edits1(k) & near)
        if hit: print(f'SCARTATO\t{name}\tsimile a {hit[:3]}'); continue
        print(f'OK\t{name}\t{k}')
if __name__ == '__main__':
    {'index': build, 'check': check}[sys.argv[1]](sys.argv[2], sys.argv[3])
