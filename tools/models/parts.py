"""Parti dei mezzi e degli apparati per il calcolo del colpo (design/13). Ogni modello è diviso in scatole: carrozzeria
esterna e organi interni, ciascuno con un ruolo, una classe di protezione e dei punti struttura. È una meccanica di
gioco: mezzi di fantasia e valori inventati, scelti perché l'esito di un colpo si legga bene, non misure di mezzi veri.
Le persone non hanno parti.

Le scatole sono scritte in coordinate dell'ingombro del modello: x da 0 (coda) a 1 (muso), y da −0,5 (destra) a 0,5
(sinistra), z da 0 (suolo) a 1 (punto più alto). Lo script rigenera la geometria di ogni modello (vehicles.py), porta le
scatole in metri sul suo ingombro vero e scrive game/Melchior/Content/Modelli/parti_mezzi.json.

Per il disegno a raggi X del riquadro di analisi lo stesso file porta il profilo del modello: gli spigoli vivi della
sua geometria (bordi liberi e pieghe oltre 28°), come segmenti in millimetri. È il mezzo vero, non uno schema.

Ruoli: struttura (non ferma il mezzo), abitacolo (posto di guida), motore, trasmissione, ruote, serbatoio (può
incendiarsi), carico, energia (generatore o batterie di un apparato), funzione (antenna, emettitore, ricevitore: ciò
per cui l'apparato esiste). Protezione: 0 telo o vetro, 1 lamiera, 2 struttura robusta, 3 blocco pieno.

Uso: python3 -I parts.py"""
import json, math, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vehicles
from mesh import Mesh

PEZZI = '/media/randolph/Data/Melchior-dati/modelli/mezzi_parti'

DIMS = '/media/randolph/Data/Melchior-dati/modelli/mezzi/dimensioni.json'
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'game', 'Melchior', 'Content', 'Modelli', 'parti_mezzi.json')
RUOLI = {'struttura', 'abitacolo', 'motore', 'trasmissione', 'ruote', 'serbatoio', 'carico', 'energia', 'funzione'}


def p(nome, ruolo, prot, punti, x, y, z, interna=False):
    return {'nome': nome, 'ruolo': ruolo, 'protezione': prot, 'punti': punti, 'x': x, 'y': y, 'z': z, 'interna': interna}


def pm(nome, ruolo, prot, punti, x, y, z, interna=False):
    """Come p, ma con la scatola in metri nelle coordinate in cui il modello è scritto in vehicles.py (prima che venga
    centrato): per i mezzi da combattimento, le cui parti seguono le misure del disegno."""
    q = p(nome, ruolo, prot, punti, x, y, z, interna)
    q['metri'] = True
    return q


def cingoli(x0, x1, y_in, w, h=0.95, punti=130):
    return [pm('cingolo destro', 'ruote', 2, punti, (x0, x1), (-y_in - w, -y_in), (0.0, h)), pm('cingolo sinistro', 'ruote', 2, punti, (x0, x1), (y_in, y_in + w), (0.0, h))]


def assi(xs, y_out, r, w, punti=70):
    out = []
    for k, x in enumerate(xs):
        out += [pm(f'ruota {k + 1} destra', 'ruote', 1, punti, (x - r, x + r), (-y_out, -y_out + w), (0.0, 2 * r)),
                pm(f'ruota {k + 1} sinistra', 'ruote', 1, punti, (x - r, x + r), (y_out - w, y_out), (0.0, 2 * r))]
    return out


def ruote(x, nome, z=(0.0, 0.30), punti=60):
    """Una coppia di ruote: due scatole ai lati, alla stessa ascissa."""
    return [p(f'{nome} destra', 'ruote', 1, punti, x, (-0.5, -0.32), z), p(f'{nome} sinistra', 'ruote', 1, punti, x, (0.32, 0.5), z)]


def camion(carico_nome, carico_ruolo, carico_prot, carico_punti):
    """Cabina avanzata, motore sotto la cabina, serbatoio sul fianco, cassone o cisterna dietro."""
    return [
        p('cabina', 'abitacolo', 1, 90, (0.72, 1.0), (-0.48, 0.48), (0.38, 0.86)),
        p('motore', 'motore', 3, 140, (0.76, 0.97), (-0.26, 0.26), (0.14, 0.38), True),
        p('trasmissione', 'trasmissione', 2, 110, (0.22, 0.76), (-0.12, 0.12), (0.12, 0.26), True),
        p('serbatoio', 'serbatoio', 1, 50, (0.50, 0.66), (-0.48, -0.26), (0.14, 0.30)),
        p('telaio', 'struttura', 2, 220, (0.02, 0.98), (-0.34, 0.34), (0.26, 0.36), True),
        p(carico_nome, carico_ruolo, carico_prot, carico_punti, (0.0, 0.69), (-0.49, 0.49), (0.37, 0.98)),
    ] + ruote((0.76, 0.92), 'ruota anteriore') + ruote((0.08, 0.30), 'ruote posteriori', punti=80)


PARTI = {
    'autocarro': camion('cassone', 'carico', 0, 120),
    'autocisterna': camion('cisterna', 'serbatoio', 1, 130),
    'auto': [
        p('abitacolo', 'abitacolo', 0, 70, (0.28, 0.70), (-0.46, 0.46), (0.42, 0.98)),
        p('cofano', 'struttura', 1, 60, (0.70, 1.0), (-0.47, 0.47), (0.36, 0.62)),
        p('motore', 'motore', 3, 100, (0.74, 0.95), (-0.30, 0.30), (0.22, 0.52), True),
        p('bagagliaio', 'carico', 1, 60, (0.0, 0.28), (-0.47, 0.47), (0.34, 0.66)),
        p('serbatoio', 'serbatoio', 1, 40, (0.10, 0.26), (-0.30, 0.30), (0.20, 0.34), True),
        p('pianale', 'struttura', 2, 150, (0.04, 0.96), (-0.40, 0.40), (0.14, 0.24), True),
    ] + ruote((0.70, 0.88), 'ruota anteriore', z=(0.0, 0.42), punti=45) + ruote((0.10, 0.28), 'ruota posteriore', z=(0.0, 0.42), punti=45),
    'furgone': [
        p('cabina', 'abitacolo', 1, 80, (0.66, 0.92), (-0.47, 0.47), (0.36, 0.90)),
        p('motore', 'motore', 3, 110, (0.82, 0.99), (-0.30, 0.30), (0.16, 0.42), True),
        p('vano di carico', 'carico', 1, 110, (0.0, 0.66), (-0.48, 0.48), (0.26, 0.98)),
        p('serbatoio', 'serbatoio', 1, 45, (0.34, 0.50), (-0.44, -0.22), (0.12, 0.24), True),
        p('pianale', 'struttura', 2, 170, (0.03, 0.97), (-0.40, 0.40), (0.12, 0.22), True),
    ] + ruote((0.74, 0.90), 'ruota anteriore', z=(0.0, 0.30), punti=50) + ruote((0.10, 0.26), 'ruota posteriore', z=(0.0, 0.30), punti=50),
    'fuoristrada': [
        p('abitacolo', 'abitacolo', 1, 85, (0.24, 0.70), (-0.47, 0.47), (0.42, 0.96)),
        p('cofano', 'struttura', 1, 70, (0.70, 1.0), (-0.47, 0.47), (0.40, 0.66)),
        p('motore', 'motore', 3, 120, (0.74, 0.96), (-0.30, 0.30), (0.26, 0.58), True),
        p('vano posteriore', 'carico', 1, 70, (0.0, 0.24), (-0.47, 0.47), (0.40, 0.92)),
        p('serbatoio', 'serbatoio', 1, 45, (0.10, 0.28), (-0.30, 0.30), (0.24, 0.38), True),
        p('telaio', 'struttura', 2, 190, (0.04, 0.96), (-0.38, 0.38), (0.20, 0.30), True),
        p('trasmissione', 'trasmissione', 2, 90, (0.26, 0.74), (-0.10, 0.10), (0.16, 0.28), True),
    ] + ruote((0.70, 0.90), 'ruota anteriore', z=(0.0, 0.40), punti=60) + ruote((0.08, 0.28), 'ruota posteriore', z=(0.0, 0.40), punti=60),
    'autobus': [
        p('posto di guida', 'abitacolo', 1, 80, (0.88, 1.0), (-0.48, 0.48), (0.28, 0.92)),
        p('vano passeggeri', 'struttura', 0, 200, (0.12, 0.88), (-0.49, 0.49), (0.28, 0.98)),
        p('motore', 'motore', 3, 150, (0.0, 0.12), (-0.36, 0.36), (0.12, 0.50)),
        p('trasmissione', 'trasmissione', 2, 110, (0.12, 0.30), (-0.12, 0.12), (0.10, 0.24), True),
        p('serbatoio', 'serbatoio', 1, 60, (0.42, 0.54), (-0.46, -0.22), (0.10, 0.24), True),
        p('pianale', 'struttura', 2, 260, (0.02, 0.98), (-0.42, 0.42), (0.18, 0.28), True),
    ] + ruote((0.76, 0.86), 'ruota anteriore', z=(0.0, 0.30), punti=70) + ruote((0.16, 0.28), 'ruote posteriori', z=(0.0, 0.30), punti=90),
    'trattore': [
        p('cabina', 'abitacolo', 0, 70, (0.18, 0.56), (-0.36, 0.36), (0.46, 1.0)),
        p('motore', 'motore', 3, 130, (0.56, 0.96), (-0.20, 0.20), (0.32, 0.62)),
        p('serbatoio', 'serbatoio', 1, 40, (0.50, 0.60), (-0.30, 0.30), (0.34, 0.50), True),
        p('trasmissione', 'trasmissione', 3, 140, (0.14, 0.56), (-0.16, 0.16), (0.22, 0.44), True),
    ] + ruote((0.72, 0.96), 'ruota anteriore', z=(0.0, 0.34), punti=50) + ruote((0.0, 0.44), 'ruota posteriore', z=(0.0, 0.62), punti=90),
    'rimorchio': [
        p('cassone', 'carico', 1, 130, (0.0, 0.84), (-0.49, 0.49), (0.40, 1.0)),
        p('telaio', 'struttura', 2, 160, (0.0, 1.0), (-0.30, 0.30), (0.28, 0.40), True),
    ] + ruote((0.28, 0.52), 'ruota', z=(0.0, 0.46), punti=60),
    'mezzo_antenna': [
        p('cabina', 'abitacolo', 1, 90, (0.70, 1.0), (-0.48, 0.48), (0.10, 0.42)),
        p('motore', 'motore', 3, 140, (0.76, 0.97), (-0.26, 0.26), (0.06, 0.18), True),
        p('trasmissione', 'trasmissione', 2, 110, (0.22, 0.76), (-0.12, 0.12), (0.05, 0.12), True),
        p('serbatoio', 'serbatoio', 1, 50, (0.50, 0.64), (-0.48, -0.26), (0.06, 0.14)),
        p('cabina degli apparati', 'funzione', 1, 110, (0.14, 0.68), (-0.48, 0.48), (0.18, 0.46)),
        p('generatore', 'energia', 1, 70, (0.0, 0.14), (-0.40, 0.40), (0.18, 0.36)),
        p('palo', 'struttura', 2, 60, (0.36, 0.44), (-0.06, 0.06), (0.46, 0.86)),
        p('antenna', 'funzione', 0, 40, (0.26, 0.54), (-0.36, 0.36), (0.86, 1.0)),
    ] + ruote((0.76, 0.92), 'ruota anteriore', z=(0.0, 0.15)) + ruote((0.08, 0.30), 'ruote posteriori', z=(0.0, 0.15), punti=80),
    # ---- Mezzi da combattimento e posizioni (design/01 §4). Protezione 3 = non superabile dal carico leggero: su un carro
    # restano il tetto della torre, il cofano del motore e i cingoli; sui mezzi leggeri cede quasi tutto.
    'carro': [
        pm('corazza dello scafo', 'struttura', 3, 600, (-1.2, 3.4), (-1.15, 1.15), (0.5, 1.35)),
        pm('posto di guida', 'abitacolo', 1, 80, (1.5, 2.5), (-0.45, 0.45), (0.65, 1.25), True),
        pm('cofano del motore', 'struttura', 2, 150, (-3.3, -1.2), (-1.15, 1.15), (1.15, 1.35)),
        pm('motore', 'motore', 2, 160, (-3.1, -1.5), (-0.9, 0.9), (0.6, 1.15), True),
        pm('serbatoi', 'serbatoio', 1, 70, (-1.5, -1.2), (-0.9, 0.9), (0.6, 1.1), True),
        pm('torre', 'struttura', 3, 420, (-2.1, 1.55), (-1.38, 1.38), (1.35, 2.0)),
        pm('tetto della torre', 'struttura', 2, 120, (-1.7, 1.0), (-1.1, 1.1), (2.0, 2.4)),
        pm('vano di combattimento', 'funzione', 1, 120, (-1.2, 0.9), (-0.8, 0.8), (1.4, 2.0), True),
        pm('cannone', 'funzione', 2, 130, (1.45, 6.3), (-0.14, 0.14), (1.66, 1.96)),
    ] + cingoli(-3.3, 3.3, 1.17, 0.55),
    'vci': [
        pm('scafo', 'struttura', 2, 380, (-3.2, 3.3), (-0.99, 0.99), (0.45, 1.85)),
        pm('posto di guida', 'abitacolo', 1, 80, (1.6, 2.6), (-0.8, 0.0), (0.7, 1.5), True),
        pm('motore', 'motore', 2, 140, (1.5, 2.9), (0.05, 0.85), (0.6, 1.4), True),
        pm('serbatoio', 'serbatoio', 1, 60, (-3.1, -2.6), (-0.8, 0.8), (0.6, 1.2), True),
        pm('vano della squadra', 'carico', 1, 120, (-2.6, 1.2), (-0.8, 0.8), (0.7, 1.75), True),
        pm('torretta', 'funzione', 2, 150, (-1.0, 1.1), (-0.75, 0.75), (1.85, 2.45)),
        pm('cannoncino', 'funzione', 1, 60, (1.0, 3.5), (-0.08, 0.08), (2.08, 2.28)),
    ] + cingoli(-3.2, 3.1, 1.0, 0.45, h=0.9, punti=110),
    'blindato_8x8': [
        pm('scafo', 'struttura', 2, 360, (-3.7, 3.9), (-1.15, 1.15), (0.5, 2.4)),
        pm('posto di guida', 'abitacolo', 1, 80, (2.0, 3.1), (-0.9, 0.9), (1.3, 2.2), True),
        pm('motore', 'motore', 2, 130, (0.9, 2.0), (-0.9, 0.0), (0.9, 1.9), True),
        pm('serbatoio', 'serbatoio', 1, 60, (-3.5, -3.0), (-0.9, 0.9), (0.8, 1.5), True),
        pm('vano della squadra', 'carico', 1, 120, (-3.0, 0.8), (-0.9, 0.9), (0.9, 2.3), True),
        pm('trasmissione', 'trasmissione', 2, 110, (-2.6, 2.7), (-0.25, 0.25), (0.5, 0.85), True),
        pm('torretta', 'funzione', 1, 90, (-0.15, 2.3), (-0.4, 0.4), (2.4, 2.86)),
    ] + assi((2.55, 1.05, -0.9, -2.4), 1.4, 0.58, 0.42),
    'tattico_4x4': [
        pm('cabina', 'abitacolo', 1, 90, (-0.9, 1.2), (-1.0, 1.0), (1.35, 2.05)),
        pm('cofano', 'struttura', 1, 70, (1.2, 2.5), (-1.05, 1.05), (0.85, 1.35)),
        pm('motore', 'motore', 3, 120, (1.3, 2.3), (-0.5, 0.5), (0.65, 1.25), True),
        pm('pianale telonato', 'carico', 0, 80, (-2.5, -0.9), (-1.01, 1.01), (1.35, 2.0)),
        pm('serbatoio', 'serbatoio', 1, 45, (-1.2, -0.6), (-0.9, -0.5), (0.6, 0.95), True),
        pm('telaio', 'struttura', 2, 200, (-2.5, 2.5), (-0.6, 0.6), (0.6, 0.85), True),
        pm('trasmissione', 'trasmissione', 2, 90, (-1.4, 1.4), (-0.15, 0.15), (0.45, 0.65), True),
    ] + assi((1.55, -1.5), 1.12, 0.5, 0.32, punti=60),
    'semovente': [
        pm('scafo', 'struttura', 2, 420, (-3.6, 3.5), (-1.09, 1.09), (0.5, 1.45)),
        pm('posto di guida', 'abitacolo', 1, 80, (2.0, 2.9), (-0.9, -0.1), (0.7, 1.35), True),
        pm('motore', 'motore', 2, 150, (1.2, 2.9), (0.0, 0.9), (0.6, 1.35), True),
        pm('serbatoio', 'serbatoio', 1, 70, (0.6, 1.2), (-0.9, 0.9), (0.6, 1.2), True),
        pm('casamatta', 'struttura', 2, 320, (-3.3, 0.9), (-1.3, 1.3), (1.45, 3.0)),
        pm('riservetta dei colpi', 'carico', 1, 90, (-3.1, -1.6), (-1.1, 1.1), (1.6, 2.8), True),
        pm('culla e caricamento', 'funzione', 1, 110, (-1.5, 0.6), (-0.6, 0.6), (1.8, 2.8), True),
        pm('obice', 'funzione', 2, 150, (0.85, 7.6), (-0.16, 0.16), (2.25, 3.05)),
    ] + cingoli(-3.6, 3.4, 1.1, 0.5),
    'lanciarazzi': [
        pm('cabina', 'abitacolo', 1, 90, (2.0, 4.3), (-1.22, 1.22), (1.3, 2.7)),
        pm('motore', 'motore', 3, 140, (2.8, 4.1), (-0.6, 0.6), (0.9, 1.6), True),
        pm('cassone degli apparati', 'energia', 1, 90, (0.5, 1.7), (-1.15, 1.15), (1.25, 2.55)),
        pm('fascio dei tubi', 'funzione', 1, 160, (-3.9, 0.6), (-1.1, 1.1), (1.6, 3.6)),
        pm('ralla', 'funzione', 2, 90, (-2.6, -1.2), (-0.7, 0.7), (1.25, 1.6)),
        pm('telaio', 'struttura', 2, 220, (-4.2, 4.2), (-0.55, 0.55), (0.85, 1.25)),
        pm('serbatoio', 'serbatoio', 1, 50, (0.2, 1.0), (-1.2, -0.7), (0.75, 1.1), True),
        pm('trasmissione', 'trasmissione', 2, 110, (-3.2, 3.0), (-0.15, 0.15), (0.6, 0.85), True),
    ] + assi((3.3, -1.3, -2.9), 1.25, 0.6, 0.36),
    'difesa_aerea': [
        pm('scafo', 'struttura', 2, 380, (-3.2, 3.3), (-1.04, 1.04), (0.5, 1.5)),
        pm('posto di guida', 'abitacolo', 1, 80, (1.9, 2.8), (-0.8, 0.0), (0.7, 1.4), True),
        pm('motore', 'motore', 2, 140, (-3.0, -1.6), (-0.9, 0.9), (0.6, 1.4), True),
        pm('serbatoio', 'serbatoio', 1, 60, (-1.6, -1.2), (-0.9, 0.9), (0.6, 1.2), True),
        pm('torre', 'struttura', 1, 160, (-1.5, 1.5), (-0.85, 0.85), (1.5, 2.5)),
        pm('gruppo elettrogeno', 'energia', 1, 70, (-1.3, -0.4), (-0.7, 0.7), (1.6, 2.3), True),
        pm('contenitore destro', 'funzione', 1, 80, (-1.25, 1.45), (-1.5, -0.9), (1.7, 2.8)),
        pm('contenitore sinistro', 'funzione', 1, 80, (-1.25, 1.45), (0.9, 1.5), (1.7, 2.8)),
        pm('radar', 'funzione', 0, 45, (-1.5, -0.5), (-0.95, 0.95), (2.5, 4.43)),
    ] + cingoli(-3.2, 3.2, 1.05, 0.5, punti=110),
    'obice_trainato': [
        pm('canna', 'funzione', 2, 130, (-1.0, 5.4), (-0.16, 0.16), (1.1, 2.25)),
        pm('affusto e culla', 'funzione', 2, 110, (-0.6, 0.6), (-0.45, 0.45), (0.7, 1.2)),
        pm('scudo', 'struttura', 1, 60, (0.69, 0.81), (-1.0, 1.0), (0.6, 1.9)),
        pm('ruota destra', 'ruote', 1, 60, (-0.55, 0.55), (-1.05, -0.77), (0.0, 1.1)),
        pm('ruota sinistra', 'ruote', 1, 60, (-0.55, 0.55), (0.77, 1.05), (0.0, 1.1)),
        pm('code', 'struttura', 2, 90, (-4.4, -0.4), (-2.1, 2.1), (0.0, 0.75)),
        pm('casse dei colpi', 'carico', 1, 60, (-2.5, -1.1), (2.3, 2.9), (0.0, 1.2)),
    ],
    'trincea': [
        pm('parapetto di coda', 'struttura', 2, 260, (-7.0, -2.2), (-2.6, 2.6), (0.0, 0.95)),
        pm('parapetto di testa', 'struttura', 2, 260, (2.2, 7.0), (-2.6, 2.6), (0.0, 0.95)),
        pm('tratto coperto', 'funzione', 1, 110, (-1.6, 2.0), (-1.1, 1.7), (0.0, 1.22)),
        pm('postazione avanzata', 'funzione', 1, 80, (4.9, 6.6), (-0.6, 0.6), (0.0, 0.85)),
        pm('casse', 'carico', 1, 50, (-6.3, -5.2), (-0.4, 0.2), (0.0, 0.75)),
    ],
    'ricovero': [
        pm('terrapieno', 'struttura', 2, 420, (-3.0, 3.0), (-2.6, 2.6), (0.0, 1.5)),
        pm('tetto di tronchi', 'struttura', 2, 240, (-3.1, 3.1), (-1.6, 1.6), (1.44, 2.0)),
        pm('locale interno', 'funzione', 1, 120, (-2.2, 2.2), (-1.2, 1.2), (0.2, 1.4), True),
        pm('ingresso', 'funzione', 1, 60, (2.8, 3.8), (-1.0, 1.1), (0.0, 1.2)),
        pm('antenna', 'energia', 0, 30, (-2.5, -2.3), (0.9, 1.1), (1.9, 4.4)),
    ],
    'disturbatore': [
        p('emettitore', 'funzione', 1, 60, (0.30, 0.70), (-0.22, 0.22), (0.30, 0.62)),
        p('antenne', 'funzione', 0, 35, (0.20, 0.80), (-0.40, 0.40), (0.62, 1.0)),
        p('batterie', 'energia', 1, 50, (0.0, 0.32), (-0.20, 0.20), (0.0, 0.26)),
        p('treppiede', 'struttura', 1, 50, (0.30, 0.70), (-0.30, 0.30), (0.0, 0.30)),
    ],
    'goniometro': [
        p('schiera di antenne', 'funzione', 0, 50, (0.20, 0.80), (-0.40, 0.40), (0.84, 1.0)),
        p('palo', 'struttura', 2, 70, (0.46, 0.54), (-0.05, 0.05), (0.10, 0.84)),
        p('ricevitore', 'funzione', 1, 60, (0.40, 0.60), (-0.12, 0.12), (0.0, 0.12)),
        p('batterie', 'energia', 1, 50, (0.60, 0.74), (-0.10, 0.10), (0.0, 0.08)),
    ],
    'postazione_droni': [
        p('banco di comando', 'funzione', 1, 70, (0.30, 0.70), (-0.34, 0.10), (0.20, 0.62)),
        p('antenna', 'funzione', 0, 35, (0.72, 0.86), (0.10, 0.30), (0.40, 1.0)),
        p('generatore', 'energia', 1, 60, (0.02, 0.24), (0.10, 0.40), (0.0, 0.36)),
        p('casse dei droni', 'carico', 1, 60, (0.44, 0.84), (0.16, 0.46), (0.0, 0.34)),
        p('telo', 'struttura', 0, 40, (0.10, 0.90), (-0.48, 0.48), (0.66, 0.90)),
    ],
}


def profilo(m, soglia=28.0, massimo=2600):
    """Spigoli vivi della mesh: bordi di una sola faccia e pieghe oltre la soglia. Restituisce segmenti (N×6, metri)."""
    tri = []
    for P, _, I in m.sections.values():
        if not P:
            continue
        V = np.concatenate(P)
        for a, b, c in I:
            tri.append((V[a], V[b], V[c]))
    key = lambda v: (int(round(v[0] * 1000)), int(round(v[1] * 1000)), int(round(v[2] * 1000)))
    edges = {}
    for a, b, c in tri:
        n = np.cross(b - a, c - a)
        ln = np.linalg.norm(n)
        if ln < 1e-10:
            continue
        n /= ln
        ka, kb, kc = key(a), key(b), key(c)
        for u, v in ((ka, kb), (kb, kc), (kc, ka)):
            if u != v:
                edges.setdefault((min(u, v), max(u, v)), []).append(n)
    while True:
        cos_s = math.cos(math.radians(soglia))
        seg = []
        for (u, v), ns in edges.items():
            vivo = len(ns) == 1
            for i in range(len(ns)):
                for j in range(i + 1, len(ns)):
                    # Due triangoli dello stesso piano (una faccia divisa in triangoli) non fanno uno spigolo.
                    if float(ns[i] @ ns[j]) < cos_s:
                        vivo = True
            if vivo:
                seg.append(u + v)
        if len(seg) <= massimo or soglia > 80:
            return seg
        soglia += 8


def pezzi(m, righe):
    """Divide la geometria del modello nei pezzi delle parti esterne: ogni triangolo va alla parte più piccola che ne
    contiene il baricentro (con 4 cm di gioco), gli altri al «resto». Restituisce {indice della parte o −1: Mesh}."""
    ext = [(i, np.array(q['centro']), np.array(q['mezze']) + 0.04) for i, q in enumerate(righe) if not q['interna']]
    ext.sort(key=lambda e: float(np.prod(e[2])))
    out = {}
    for mat, (P, N, I) in m.sections.items():
        if not I:
            continue
        V, Nn = np.concatenate(P), np.concatenate(N)
        for a, b, c in I:
            g = (V[a] + V[b] + V[c]) / 3
            k = next((i for i, cc, hh in ext if np.all(np.abs(g - cc) <= hh)), -1)
            Pp, Np, Ip = out.setdefault(k, Mesh())._sec(mat)
            base = sum(len(x) for x in Pp)
            Pp.append(np.array([V[a], V[b], V[c]]))
            Np.append(np.array([Nn[a], Nn[b], Nn[c]]))
            Ip.append((base, base + 1, base + 2))
    return out


def build():
    os.makedirs(PEZZI, exist_ok=True)
    for f in os.listdir(PEZZI):
        if f.endswith('.glb'):
            os.remove(os.path.join(PEZZI, f))
    dims = json.load(open(DIMS))
    out, errori = {}, []
    for nome, parti in PARTI.items():
        d = dims[nome]
        # Geometria vera del modello, portata come fa vehicles.build: base a z = 0, centrata se il modello lo chiede.
        tipo, fn, _, centra = vehicles.MODELS[nome]
        m = fn()[0]
        lo, hi = m.bounds()
        sposta = np.array([-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2, -lo[2]]) if centra else np.array([0, 0, -lo[2]])
        vehicles.shift(m, sposta)
        lo, hi = m.bounds()
        L, W, H = (float(v) for v in hi - lo)
        if abs(L - d['l']) > 0.01 or abs(W - d['w']) > 0.01 or abs(H - d['h']) > 0.01:
            errori.append(f'{nome}: la geometria rigenerata non ha le misure di dimensioni.json')
        cx, cy = float(lo[0] + hi[0]) / 2, float(lo[1] + hi[1]) / 2
        spigoli = profilo(m)
        righe, nomi = [], set()
        for q in parti:
            (x0, x1), (y0, y1), (z0, z1) = q['x'], q['y'], q['z']
            if q.get('metri'):
                # Dai metri del disegno alle frazioni dell'ingombro vero (dopo lo spostamento del modello).
                (x0, x1), (y0, y1), (z0, z1) = [((a + sposta[k] - lo[k]) / (hi[k] - lo[k]) - (0.5 if k == 1 else 0.0), (b + sposta[k] - lo[k]) / (hi[k] - lo[k]) - (0.5 if k == 1 else 0.0))
                                                for k, (a, b) in enumerate(((x0, x1), (y0, y1), (z0, z1)))]
                x0, x1, y0, y1, z0, z1 = max(x0, 0.0), min(x1, 1.0), max(y0, -0.5), min(y1, 0.5), max(z0, 0.0), min(z1, 1.0)
            if not (0 <= x0 < x1 <= 1 and -0.5 <= y0 < y1 <= 0.5 and 0 <= z0 < z1 <= 1):
                errori.append(f'{nome}: scatola di «{q["nome"]}» fuori dall\'ingombro')
            if q['ruolo'] not in RUOLI or not 0 <= q['protezione'] <= 3 or q['punti'] <= 0:
                errori.append(f'{nome}: «{q["nome"]}» con ruolo, protezione o punti non validi')
            if q['nome'] in nomi:
                errori.append(f'{nome}: due parti chiamate «{q["nome"]}»')
            nomi.add(q['nome'])
            righe.append({'nome': q['nome'], 'ruolo': q['ruolo'], 'protezione': q['protezione'], 'punti': q['punti'], 'interna': q['interna'],
                          'centro': [round(cx + (x0 + x1) / 2 * L - L / 2, 3), round(cy + (y0 + y1) / 2 * W, 3), round((z0 + z1) / 2 * H, 3)],
                          'mezze': [round((x1 - x0) / 2 * L, 3), round((y1 - y0) / 2 * W, 3), round((z1 - z0) / 2 * H, 3)]})
        ruoli = {q['ruolo'] for q in parti}
        if d['tipo'] == 'mezzo' and nome != 'rimorchio' and not {'motore', 'abitacolo', 'ruote'} <= ruoli:
            errori.append(f'{nome}: a un mezzo servono motore, abitacolo e ruote')
        if d['tipo'] == 'apparato' and not {'funzione', 'energia'} <= ruoli:
            errori.append(f'{nome}: a un apparato servono funzione ed energia')
        # Pezzi del modello per l'estetica del danno: una mesh per parte esterna che ha geometria, più il resto.
        divisi = pezzi(m, righe)
        for k, pm in divisi.items():
            pm.write_glb(f'{PEZZI}/{nome}__{"resto" if k < 0 else k}.glb', f'{nome}__{"resto" if k < 0 else k}')
        for i, r in enumerate(righe):
            r['pezzo'] = i in divisi
        tri_resto = divisi[-1].triangles() if -1 in divisi else 0
        out[nome] = {'resto': -1 in divisi, 'tipo': d['tipo'], 'ingombro': [round(L, 3), round(W, 3), round(H, 3)], 'centro': [round(cx, 3), round(cy, 3)], 'parti': righe,
                     'spigoli': [c for sgm in spigoli for c in sgm]}
        print(f'{nome}: {len(righe)} parti, {sum(q["punti"] for q in parti)} punti struttura, profilo di {len(spigoli)} spigoli; '
              f'{sum(1 for k in divisi if k >= 0)} pezzi, al resto {100 * tri_resto // max(m.triangles(), 1)} % dei triangoli')
    for n, d in dims.items():
        if d['tipo'] != 'persona' and n not in PARTI:
            errori.append(f'{n}: modello senza parti')
    json.dump(out, open(OUT, 'w'), ensure_ascii=False, separators=(',', ':'))
    for e in errori:
        print('ERRORE ' + e)
    return not errori


if __name__ == '__main__':
    sys.exit(0 if build() else 1)
