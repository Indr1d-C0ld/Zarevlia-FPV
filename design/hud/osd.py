"""Catalogo dell'OSD del visore (genera elementi_osd.csv, avvisi_osd.csv, disposizioni_osd.csv).

Specifica: design/05_hud_e_stazione_di_terra.md (approvata).

Elementi: id, gruppo, tipo, sorgente, cifre, decimali, segno, prefisso, suffisso, larghezza, nome_it, nome_en
- tipo:     numero · tempo (mm:ss) · testo · freccia_casa · bussola · barra · orizzonte · barre_laterali · mirino ·
            inclinazione_camera · avvisi
- sorgente: campo dei dati OSD (numerico o testo) prodotti dall'adattatore del simulatore
- prefisso/suffisso: nomi dei glifi del font Melchior (vedi Glyph in hud/include/mel/osd.hpp)
Gli elementi "centrati" (orizzonte, barre, mirino, inclinazione, avvisi, bussola) si posizionano dal centro.

Avvisi: id, priorita, testo_it, testo_en, condizione, lampeggia, fisso, tenuta_s
- condizione: termini "campo op valore|campo" uniti da & (tutti) o | (almeno uno); campo mancante = falso
- fisso: sempre visibile nella sua riga, fuori dalla coda (per esempio CARICO ARMATO)

Disposizioni: preset, elemento, x_an, y_an, x_hd, y_hd (griglia analogica 30×16 e HD 53×20)
"""
import csv, sys

GRID = {'an': (30, 16), 'hd': (53, 20)}

# id, gruppo, tipo, sorgente, cifre, decimali, segno, prefisso, suffisso, larghezza, nome_it, nome_en
ELEMENTS = [
('tensione', 'Energia', 'numero', 'batt_v', 2, 1, 0, 'BATT', 'VOLT', 0, 'Tensione del pacco', 'Pack voltage'),
('tensione_cella', 'Energia', 'numero', 'batt_v_cella', 1, 2, 0, 'BATT', 'VOLT', 0, 'Tensione per cella', 'Cell voltage'),
('corrente', 'Energia', 'numero', 'batt_a', 3, 1, 0, '', 'AMP', 0, 'Corrente', 'Current'),
('mah', 'Energia', 'numero', 'mah', 4, 0, 0, '', 'MAH', 0, 'Carica consumata', 'Consumed charge'),
('potenza', 'Energia', 'numero', 'potenza_w', 4, 0, 0, '', 'WATT', 0, 'Potenza', 'Power'),
('efficienza', 'Energia', 'numero', 'efficienza', 4, 0, 0, '', 'MAHKM', 0, 'Efficienza', 'Efficiency'),
('autonomia', 'Energia', 'tempo', 'autonomia_s', 0, 0, 0, 'CLOCK', '', 0, 'Autonomia stimata', 'Estimated endurance'),
('temp_batteria', 'Energia', 'numero', 'batt_temp', 2, 0, 1, 'BATT', 'CELSIUS', 0, 'Temperatura della batteria', 'Battery temperature'),
('modalita', 'Volo', 'testo', 'modalita', 0, 0, 0, '', '', 6, 'Modalità di volo', 'Flight mode'),
('tempo_volo', 'Volo', 'tempo', 'tempo_volo', 0, 0, 0, 'FLYTIME', '', 0, 'Tempo di volo', 'Flight time'),
('gas', 'Volo', 'numero', 'gas_pct', 3, 0, 0, 'THR', '', 0, 'Gas', 'Throttle'),
('quota', 'Volo', 'numero', 'quota', 4, 0, 1, 'ALT', 'M', 0, 'Quota', 'Altitude'),
('vario', 'Volo', 'numero', 'vario', 2, 1, 1, 'VARIO', 'MS', 0, 'Variometro', 'Vertical speed'),
('velocita', 'Volo', 'numero', 'velocita_kmh', 3, 0, 0, '', 'KMH', 0, 'Velocità al suolo', 'Ground speed'),
('casa', 'Navigazione', 'freccia_casa', 'casa_distanza', 4, 0, 0, '', 'M', 0, 'Direzione e distanza di casa', 'Home direction and distance'),
('prua', 'Navigazione', 'numero', 'prua', 3, 0, 0, 'HEADING', 'DEG', 0, 'Prua', 'Heading'),
('bussola', 'Navigazione', 'bussola', 'prua', 0, 0, 0, '', '', 9, 'Bussola', 'Compass tape'),
('satelliti', 'Navigazione', 'numero', 'satelliti', 2, 0, 0, 'SAT', '', 0, 'Satelliti', 'Satellites'),
('coordinate', 'Navigazione', 'testo', 'coord_zrv', 0, 0, 0, '', '', 19, 'Coordinate ZRV', 'ZRV grid position'),
('rssi', 'Collegamento', 'numero', 'rssi_dbm', 3, 0, 1, 'RSSI', 'DBM', 0, 'Potenza ricevuta', 'Received power'),
('lq', 'Collegamento', 'numero', 'lq', 3, 0, 0, 'LQ', 'PCT', 0, 'Qualità del collegamento', 'Link quality'),
('snr', 'Collegamento', 'numero', 'snr', 2, 0, 1, 'SNR', 'DB', 0, 'Rapporto segnale/rumore', 'Signal-to-noise ratio'),
('vtx', 'Collegamento', 'numero', 'vtx_mw', 4, 0, 0, 'VTX', 'MW', 0, 'Potenza del VTX', 'VTX power'),
('temp_vtx', 'Collegamento', 'numero', 'vtx_temp', 3, 0, 0, 'VTX', 'CELSIUS', 0, 'Temperatura del VTX', 'VTX temperature'),
('canale', 'Collegamento', 'testo', 'canale', 0, 0, 0, '', '', 6, 'Canale video', 'Video channel'),
('ripetitore', 'Collegamento', 'testo', 'ripetitore', 0, 0, 0, '', '', 12, 'Ripetitore', 'Relay'),
('fibra_rimasta', 'Fibra', 'numero', 'fibra_rimasta_km', 2, 2, 0, 'FIBER', 'KM', 0, 'Fibra rimasta', 'Fiber left'),
('fibra_tensione', 'Fibra', 'barra', 'fibra_tensione_frac', 0, 0, 0, 'FIBER', '', 6, 'Tensione della fibra', 'Fiber tension'),
('spoletta', 'Carico', 'testo', 'spoletta', 0, 0, 0, '', '', 6, 'Spoletta', 'Fuze'),
('temp_motori', 'Motori', 'numero', 'motori_temp_max', 3, 0, 0, 'MOTOR', 'CELSIUS', 0, 'Temperatura dei motori', 'Motor temperature'),
('telecamera', 'Telecamera', 'testo', 'telecamera', 0, 0, 0, '', '', 7, 'Modalità della telecamera', 'Camera mode'),
('orizzonte', 'Assetto', 'orizzonte', '', 0, 0, 0, '', '', 9, 'Orizzonte artificiale', 'Artificial horizon'),
('barre_laterali', 'Assetto', 'barre_laterali', '', 0, 0, 0, '', '', 15, 'Barre laterali', 'Sidebars'),
('mirino', 'Mirino', 'mirino', '', 0, 0, 0, '', '', 3, 'Mirino', 'Crosshair'),
('inclinazione_camera', 'Mirino', 'inclinazione_camera', 'inclinazione_camera_deg', 0, 0, 0, '', '', 1, 'Riferimento dell\'inclinazione', 'Camera tilt reference'),
('avvisi', 'Avvisi', 'avvisi', '', 0, 0, 0, '', '', 22, 'Avvisi', 'Warnings'),
]
CENTERED = {'orizzonte', 'barre_laterali', 'mirino', 'inclinazione_camera', 'avvisi', 'bussola'}

# id, priorita, testo_it, testo_en, condizione, lampeggia, fisso, tenuta_s
WARNINGS = [
('rientro', 1, 'RIENTRO', 'RETURNING', 'failsafe>=2 & failsafe_soccorso>=1', 1, 0, 0),
('atterraggio', 1, 'ATTERRAGGIO', 'LANDING', 'failsafe>=2 & failsafe_soccorso<1', 1, 0, 0),
('failsafe', 1, 'FAILSAFE', 'FAILSAFE', 'failsafe>=1', 1, 0, 0),
('batteria_critica', 2, 'BATTERIA CRITICA', 'BATTERY CRITICAL', 'batt_v_cella<=v_critica | brownout>=1', 1, 0, 2),
('fibra_interrotta', 3, 'FIBRA INTERROTTA', 'FIBER BROKEN', 'fibra_interrotta>=1', 1, 0, 0),
('segnale_basso', 3, 'SEGNALE BASSO', 'LOW SIGNAL', 'lq<50', 1, 0, 1),
('disturbo', 4, 'DISTURBO', 'INTERFERENCE', 'disturbo>=1', 1, 0, 2),
('carico_armato', 5, 'CARICO ARMATO', 'PAYLOAD ARMED', 'spoletta_armata>=1', 0, 1, 0),
('batteria_bassa', 6, 'BATTERIA BASSA', 'BATTERY LOW', 'batt_v_cella<=v_riserva', 1, 0, 3),
('gps_perso', 7, 'GPS PERSO', 'GPS LOST', 'gps_fix<1 & gps_atteso>=1', 1, 0, 0),
('gps_incoerente', 7, 'GPS INCOERENTE', 'GPS INCONSISTENT', 'gps_scarto>=gps_scarto_max', 1, 0, 5),
('vtx_caldo', 8, 'VTX CALDO', 'VTX HOT', 'vtx_riduzione>=1', 1, 0, 2),
('motore_caldo', 8, 'MOTORE CALDO', 'MOTOR HOT', 'motori_temp_max>=t_motore_max | limitatore>=1', 1, 0, 2),
('vibrazioni', 9, 'VIBRAZIONI', 'VIBRATION', 'vibrazioni>=soglia_vibrazioni', 1, 0, 3),
('fibra_poca', 10, 'FIBRA 10%', 'FIBER 10%', 'fibra_presente>=1 & fibra_rimasta_frac<=0.1', 1, 0, 0),
]

_ESS = [('lq', 1, 1), ('modalita', 1, 2), ('tempo_volo', 23, 1), ('satelliti', 25, 2), ('orizzonte', 15, 7),
        ('barre_laterali', 15, 7), ('mirino', 15, 7), ('avvisi', 15, 10), ('casa', 12, 12), ('tensione_cella', 1, 13),
        ('mah', 1, 14), ('corrente', 7, 14), ('spoletta', 14, 14), ('quota', 23, 13), ('velocita', 24, 14)]
# Disposizione completa, quella predefinita in gioco: tutto ciò che un pilota tiene a schermo in un volo vero.
_COM = [('bussola', 15, 0), ('prua', 13, 1), ('lq', 1, 1), ('rssi', 1, 2), ('snr', 1, 3), ('modalita', 1, 4), ('gas', 1, 5),
        ('tempo_volo', 23, 1), ('satelliti', 25, 2), ('vtx', 22, 3), ('canale', 23, 4), ('temp_motori', 24, 5),
        ('ripetitore', 9, 2), ('orizzonte', 15, 7), ('barre_laterali', 15, 7), ('mirino', 15, 7), ('inclinazione_camera', 15, 7),
        ('avvisi', 15, 10), ('autonomia', 23, 11), ('casa', 12, 12), ('tensione', 1, 12), ('tensione_cella', 1, 13),
        ('potenza', 7, 13), ('mah', 1, 14), ('corrente', 7, 14), ('spoletta', 14, 14), ('vario', 22, 12), ('quota', 23, 13),
        ('velocita', 24, 14), ('coordinate', 5, 15)]
_RADIO = {'rssi', 'snr', 'vtx', 'canale', 'ripetitore'}
PRESETS = {
    'Completo': _COM,
    'Completo fibra': [x for x in _COM if x[0] not in _RADIO] + [('fibra_rimasta', 1, 2), ('fibra_tensione', 1, 3)],
    'Essenziale': _ESS,
    'Attacco': _ESS + [('bussola', 15, 0), ('inclinazione_camera', 15, 7), ('gas', 1, 3), ('temp_motori', 23, 3)],
    'Lungo raggio': _ESS + [('rssi', 1, 3), ('snr', 1, 4), ('vtx', 22, 3), ('ripetitore', 8, 1), ('coordinate', 5, 15),
                            ('efficienza', 23, 12), ('autonomia', 23, 11)],
    'Fibra': _ESS + [('fibra_rimasta', 1, 3), ('fibra_tensione', 1, 4), ('efficienza', 23, 12)],
    'Ricognizione': [x for x in _ESS if x[0] != 'spoletta'] + [('coordinate', 5, 15), ('telecamera', 1, 3), ('prua', 24, 3),
                                                           ('bussola', 15, 0), ('vario', 22, 12)],
    'Addestramento': [('tempo_volo', 23, 1), ('modalita', 1, 2), ('lq', 1, 1), ('gas', 1, 3), ('mirino', 15, 7),
                      ('avvisi', 15, 10), ('tensione_cella', 1, 13), ('mah', 1, 14), ('velocita', 24, 14), ('quota', 23, 13)],
}

def width(e):
    _, _, tipo, _, cifre, dec, segno, pre, suf, larg, *_ = e
    if tipo == 'numero':
        return (1 if pre else 0) + segno + cifre + (dec + 1 if dec else 0) + (1 if suf else 0)
    if tipo == 'tempo':
        return (1 if pre else 0) + 5
    if tipo == 'freccia_casa':
        return 1 + cifre + 1
    if tipo == 'barra':
        return (1 if pre else 0) + larg
    return larg

def to_hd(eid, x, y, w):
    if eid in CENTERED:
        return x + 11, (y if y <= 4 else y + 4 if y >= 11 else y + 2)
    xh = x + 23 if x + w > 20 else x + 11 if x >= 10 else x
    yh = y if y <= 5 else y + 4 if y >= 11 else y + 2
    return xh, yh

if __name__ == '__main__':
    el = {e[0]: e for e in ELEMENTS}
    err = []
    rows = []
    for name, items in PRESETS.items():
        for grid in ('an', 'hd'):
            cols, nrows = GRID[grid]
            occ = {}
            for eid, x, y in items:
                if eid not in el: err.append(f'{name}: elemento sconosciuto {eid}'); continue
                w = width(el[eid])
                if grid == 'hd': x, y = to_hd(eid, x, y, w)
                if eid in CENTERED:
                    x0 = x - w // 2
                    if eid in ('orizzonte', 'barre_laterali', 'mirino', 'inclinazione_camera'): continue  # sovrapposti per natura
                else:
                    x0 = x
                if x0 < 0 or x0 + w > cols or y < 0 or y >= nrows:
                    err.append(f'{name}/{grid}: {eid} fuori dalla griglia ({x0},{y},w={w})')
                for c in range(x0, x0 + w):
                    if (c, y) in occ: err.append(f'{name}/{grid}: {eid} si sovrappone a {occ[(c, y)]} in ({c},{y})')
                    occ[(c, y)] = eid
        for eid, x, y in items:
            xh, yh = to_hd(eid, x, y, width(el[eid]))
            rows.append((name, eid, x, y, xh, yh))
    with open('elementi_osd.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['id', 'gruppo', 'tipo', 'sorgente', 'cifre', 'decimali', 'segno', 'prefisso', 'suffisso', 'larghezza', 'nome_it', 'nome_en'])
        w.writerows(ELEMENTS)
    with open('avvisi_osd.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['id', 'priorita', 'testo_it', 'testo_en', 'condizione', 'lampeggia', 'fisso', 'tenuta_s'])
        w.writerows(WARNINGS)
    with open('disposizioni_osd.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['preset', 'elemento', 'x_an', 'y_an', 'x_hd', 'y_hd'])
        w.writerows(rows)
    print('elementi', len(ELEMENTS), '| avvisi', len(WARNINGS), '| disposizioni', len(PRESETS), '| errori', len(err))
    for e in err: print(' -', e)
    sys.exit(1 if err else 0)
