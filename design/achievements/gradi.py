"""Gradi di carriera del profilo (genera gradi.csv): 10 gradi x 3 livelli = 30.
Soglia del livello n (1..30): 10000 * ((n-1)/29)^1.8, arrotondata a 5 punti.
Il grado massimo richiede circa l'83% dei punti disponibili (12.095)."""
import csv, sys

GRADI = [
    ('Recluta operatore', 'Operator Recruit'),
    ('Allievo operatore', 'Operator Trainee'),
    ('Operatore', 'Operator'),
    ('Operatore scelto', 'Senior Operator'),
    ('Pilota d\'attacco', 'Strike Pilot'),
    ('Capo equipaggio', 'Crew Chief'),
    ('Capo squadra', 'Team Leader'),
    ('Istruttore', 'Instructor'),
    ('Comandante di sezione', 'Section Commander'),
    ('Maestro operatore', 'Master Operator'),
]
LIV = ['I', 'II', 'III']

def rows():
    out = []
    for g, (it, en) in enumerate(GRADI):
        for l, r in enumerate(LIV):
            n = g * 3 + l + 1
            pts = int(round(10000 * ((n - 1) / 29) ** 1.8 / 5) * 5)
            out.append([f'Grado.{n:02d}', n, f'{it} {r}', f'{en} {r}', pts])
    return out

if __name__ == '__main__':
    w = csv.writer(open(sys.argv[1] if len(sys.argv) > 1 else 'gradi.csv', 'w', newline=''))
    w.writerow(['id', 'livello', 'nome_it', 'nome_en', 'punti_minimi'])
    r = rows(); w.writerows(r)
    print(len(r), 'gradi;', ', '.join(f'{x[2]}={x[4]}' for x in r))
