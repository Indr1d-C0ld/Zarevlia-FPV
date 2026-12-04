"""Importa in Unreal i modelli procedurali di tools/models (.glb): mesh statiche con Nanite e i materiali di Melchior
assegnati per nome dello slot (il nome del materiale nel glTF). I materiali importati dal glTF si cancellano.

Uso: UnrealEditor-Cmd Melchior.uproject -run=pythonscript -script="<questo file> <cartella dei .glb> <percorso /Game>"
Esempio: ... import_models.py /media/randolph/Data/Melchior-dati/modelli/alberi /Game/Modelli/Alberi"""
import glob, os, shutil, sys
import unreal

src, dest = sys.argv[-2], sys.argv[-1]
MAT_DIR = '/Game/Modelli/Materiali'
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary

REBUILD = os.environ.get('MEL_RIFAI_MATERIALI') == '1'
# Nanite sì o no (MEL_NANITE=0 per gli alberi: milioni di istanze leggere vanno meglio con l'albero di culling delle
# istanze e la distanza di disegno, che con Nanite passano invece tutte dalla scena GPU).
NANITE = os.environ.get('MEL_NANITE', '1') == '1'
# Colori lineari dei materiali dei modelli (a tinta unita, per ora). Con un secondo colore, ogni istanza ne sceglie una
# miscela a caso (PerInstanceRandom): alberi e case non tutti uguali.
VARIANTS = {
    'Aghi': (0.025, 0.045, 0.02), 'Foglie': (0.045, 0.06, 0.015), 'Foglie_chiare': (0.06, 0.075, 0.02), 'Corteccia': (0.06, 0.05, 0.04), 'Foglie_salice': (0.07, 0.085, 0.05),
}
# Tavolozze: ogni istanza sceglie uno dei colori (muri e tetti delle case non tutti uguali).
PALETTES = {
    'Muro_casa': [(0.62, 0.60, 0.55), (0.55, 0.43, 0.22), (0.30, 0.42, 0.50), (0.40, 0.50, 0.36), (0.32, 0.15, 0.09), (0.58, 0.55, 0.45)],
    'Tetto_casa': [(0.16, 0.16, 0.17), (0.26, 0.07, 0.04), (0.06, 0.14, 0.10), (0.30, 0.30, 0.30), (0.20, 0.12, 0.07)],
    # Mezzi e persone (tools/models/vehicles.py). Carrozzeria: tavolozza civile (bianco, argento, blu, rosso scuro, verde,
    # beige) come valore di partenza; i colori di fazione li darà il gioco per istanza (tools/models/README.md).
    'Carrozzeria': [(0.70, 0.70, 0.68), (0.42, 0.43, 0.45), (0.03, 0.08, 0.22), (0.22, 0.02, 0.02), (0.04, 0.12, 0.06), (0.50, 0.42, 0.28)],
    'Abito_sopra': [(0.05, 0.08, 0.18), (0.25, 0.05, 0.04), (0.12, 0.12, 0.12), (0.35, 0.30, 0.20), (0.06, 0.12, 0.07), (0.45, 0.45, 0.42)],
    'Abito_sotto': [(0.02, 0.03, 0.06), (0.03, 0.03, 0.03), (0.10, 0.08, 0.06), (0.14, 0.14, 0.13)],
    # Carrozzerie per fazione: il gioco le sostituisce allo slot Carrozzeria secondo il lato del mezzo.
    'Carrozzeria_U': [(0.045, 0.048, 0.052), (0.07, 0.085, 0.065), (0.055, 0.06, 0.06)],          # grafite, grigio-verde scuro
    'Carrozzeria_K': [(0.33, 0.25, 0.11), (0.20, 0.25, 0.17), (0.26, 0.24, 0.14)],                # ocra, verde salvia
    'Carrozzeria_N': [(0.80, 0.80, 0.78), (0.78, 0.79, 0.80)],                                    # bianco degli osservatori
}
COLORS = {
    'Intonaco_chiesa': ((0.75, 0.73, 0.68), 0.9), 'Tetto_chiesa': ((0.05, 0.16, 0.10), 0.7),
    'Corteccia': ((0.09, 0.055, 0.032), 0.9), 'Aghi': ((0.018, 0.04, 0.014), 0.85), 'Foglie': ((0.022, 0.055, 0.012), 0.8),
    'Foglie_chiare': ((0.04, 0.07, 0.018), 0.8), 'Foglie_salice': ((0.09, 0.11, 0.07), 0.8),
    'Corteccia_betulla': ((0.55, 0.53, 0.48), 0.85),
    'Intonaco_bianco': ((0.62, 0.60, 0.55), 0.9), 'Intonaco_ocra': ((0.50, 0.40, 0.22), 0.9), 'Intonaco_azzurro': ((0.33, 0.45, 0.50), 0.9),
    'Mattone': ((0.30, 0.13, 0.08), 0.9), 'Pannelli': ((0.45, 0.45, 0.42), 0.9), 'Cemento': ((0.30, 0.29, 0.27), 0.9),
    'Lamiera': ((0.28, 0.31, 0.26), 0.5), 'Lamiera_ruggine': ((0.25, 0.11, 0.05), 0.7), 'Tetto_grigio': ((0.20, 0.20, 0.21), 0.8),
    'Tetto_rosso': ((0.28, 0.08, 0.05), 0.8), 'Legno': ((0.18, 0.11, 0.06), 0.85), 'Vetro': ((0.02, 0.025, 0.03), 0.1),
    'Infisso': ((0.55, 0.55, 0.52), 0.6), 'Oro': ((0.6, 0.42, 0.12), 0.35), 'Macerie': ((0.20, 0.18, 0.16), 1.0),
    # Mezzi, apparati e persone.
    'Carrozzeria': ((0.30, 0.30, 0.30), 0.5), 'Telone': ((0.10, 0.12, 0.07), 0.95), 'Gomma': ((0.012, 0.012, 0.012), 0.9),
    'Metallo_scuro': ((0.035, 0.037, 0.04), 0.6), 'Metallo_chiaro': ((0.45, 0.46, 0.47), 0.4), 'Fari': ((0.85, 0.80, 0.60), 0.2),
    'Sigla': ((0.02, 0.06, 0.25), 0.6), 'Mimetico': ((0.06, 0.08, 0.04), 1.0), 'Pelle': ((0.55, 0.36, 0.26), 0.8),
    'Abito_sopra': ((0.05, 0.08, 0.18), 0.9), 'Abito_sotto': ((0.03, 0.03, 0.03), 0.9), 'Scarpe': ((0.02, 0.018, 0.015), 0.8),
    # Velivoli: l'elica del quadricottero e il disco semitrasparente che la sostituisce quando gira veloce.
    'Elica': ((0.03, 0.032, 0.035), 0.45), 'Disco_elica': ((0.05, 0.052, 0.055), 0.6),
    # Estetica del danno (design/13): parte danneggiata (annerita), parte fuori uso (bruciata), fumo e fiamma.
    'Interno': ((0.05, 0.047, 0.044), 0.95), 'Annerito': ((0.075, 0.068, 0.06), 0.95), 'Bruciato': ((0.012, 0.011, 0.01), 1.0), 'Fumo': ((0.03, 0.03, 0.032), 1.0),
    'Fiamma': ((1.0, 0.45, 0.08), 1.0),
}
# Materiali semitrasparenti: opacità. Materiali che emettono luce: intensità.
TRANSLUCENT = {'Disco_elica': 0.26, 'Fumo': 0.42, 'Fiamma': 0.75}
EMISSIVE = {'Fiamma': 14.0}
# Materiali che non appartengono a un modello: si creano importando la cartella indicata.
EXTRA = {'mezzi': ('Carrozzeria_U', 'Carrozzeria_K', 'Carrozzeria_N'), 'mezzi_parti': ('Annerito', 'Bruciato', 'Fumo', 'Fiamma')}


def material(name):
    path = f'{MAT_DIR}/M_{name}'
    if eal.does_asset_exist(path):
        if not REBUILD or name in done:
            return unreal.load_asset(path)
        eal.delete_asset(path)
    done.add(name)
    col, rough = COLORS.get(name, ((0.5, 0.5, 0.5), 0.9))
    m = tools.create_asset(f'M_{name}', MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('used_with_nanite', True)
    c = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -600, 0)
    c.set_editor_property('constant', unreal.LinearColor(*col, 1.0))
    if name in PALETTES:
        # Colore k-esimo se PerInstanceRandom cade nel k-esimo intervallo: catena di If sulle soglie k/n.
        rnd = mel.create_material_expression(m, unreal.MaterialExpressionPerInstanceRandom, -1200, 0)
        cols = PALETTES[name]
        out = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -1000, -200)
        out.set_editor_property('constant', unreal.LinearColor(*cols[0], 1.0))
        for k in range(1, len(cols)):
            ck = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -1000, k * 120)
            ck.set_editor_property('constant', unreal.LinearColor(*cols[k], 1.0))
            th = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -1000, k * 120 + 60)
            th.set_editor_property('r', k / len(cols))
            node = mel.create_material_expression(m, unreal.MaterialExpressionIf, -700 + k * 60, k * 100)
            mel.connect_material_expressions(rnd, '', node, 'A')
            mel.connect_material_expressions(th, '', node, 'B')
            mel.connect_material_expressions(ck, '', node, 'A > B')
            mel.connect_material_expressions(ck, '', node, 'A == B')
            mel.connect_material_expressions(out, '', node, 'A < B')
            out = node
        mel.connect_material_property(out, '', unreal.MaterialProperty.MP_BASE_COLOR)
    elif name in VARIANTS:
        c2 = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -600, 120)
        c2.set_editor_property('constant', unreal.LinearColor(*VARIANTS[name], 1.0))
        rnd = mel.create_material_expression(m, unreal.MaterialExpressionPerInstanceRandom, -600, 240)
        lerp = mel.create_material_expression(m, unreal.MaterialExpressionLinearInterpolate, -300, 60)
        mel.connect_material_expressions(c, '', lerp, 'A')
        mel.connect_material_expressions(c2, '', lerp, 'B')
        mel.connect_material_expressions(rnd, '', lerp, 'Alpha')
        mel.connect_material_property(lerp, '', unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        mel.connect_material_property(c, '', unreal.MaterialProperty.MP_BASE_COLOR)
    r = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 200)
    r.set_editor_property('r', rough)
    mel.connect_material_property(r, '', unreal.MaterialProperty.MP_ROUGHNESS)
    if name in TRANSLUCENT:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        m.set_editor_property('two_sided', True)
        o = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 320)
        o.set_editor_property('r', TRANSLUCENT[name])
        mel.connect_material_property(o, '', unreal.MaterialProperty.MP_OPACITY)
    if name in EMISSIVE:
        e = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -600, 420)
        e.set_editor_property('constant', unreal.LinearColor(col[0] * EMISSIVE[name], col[1] * EMISSIVE[name], col[2] * EMISSIVE[name], 1.0))
        mel.connect_material_property(e, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(m)
    eal.save_loaded_asset(m)
    return m


done = set()
count = 0
for f in sorted(g for g in glob.glob(os.path.join(src, '*.glb')) if '_LOD' not in g):
    name = 'SM_' + os.path.splitext(os.path.basename(f))[0]
    task = unreal.AssetImportTask()
    for k, v in (('filename', f), ('destination_path', dest), ('destination_name', name), ('automated', True), ('replace_existing', True),
                 ('save', False)):
        task.set_editor_property(k, v)
    tools.import_asset_tasks([task])
    mesh = None
    for p in task.get_editor_property('imported_object_paths'):
        a = unreal.load_asset(p)
        if isinstance(a, unreal.StaticMesh):
            mesh = a
    if mesh is None:
        unreal.log_error(f'Melchior: {f} non ha prodotto una mesh statica')
        continue
    # Materiali per slot; poi via i materiali e le texture creati dall'importatore.
    sm = mesh.get_editor_property('static_materials')
    for i, s in enumerate(sm):
        slot = str(s.get_editor_property('material_slot_name'))
        mesh.set_material(i, material(slot))
    nanite = mesh.get_editor_property('nanite_settings')
    nanite.set_editor_property('enabled', NANITE)
    mesh.set_editor_property('nanite_settings', nanite)
    if not NANITE:
        # Senza Nanite, livelli di dettaglio scritti da tools/models (<nome>_LOD1.glb, _LOD2.glb): si importano a parte e
        # si copiano nella mesh come LOD1 e LOD2, poi si fissano le dimensioni a schermo dei passaggi.
        base_name = os.path.splitext(os.path.basename(f))[0]
        lod_meshes = []
        for k in (1, 2):
            lf = os.path.join(src, f'{base_name}_LOD{k}.glb')
            if not os.path.exists(lf):
                break
            t = unreal.AssetImportTask()
            for kk, vv in (('filename', lf), ('destination_path', '/Game/Modelli/Temp'), ('destination_name', f'LOD_{base_name}_{k}'),
                           ('automated', True), ('replace_existing', True), ('save', False)):
                t.set_editor_property(kk, vv)
            tools.import_asset_tasks([t])
            src_mesh = next((unreal.load_asset(p) for p in t.get_editor_property('imported_object_paths')
                             if isinstance(unreal.load_asset(p), unreal.StaticMesh)), None)
            if src_mesh is not None:
                lod_meshes.append(src_mesh)
        unreal.MelTerrainLibrary.set_lods_from_meshes(mesh, lod_meshes, [1.0, 0.1, 0.03])
        # La copia dei LOD aggiunge slot propri (nome del materiale, a volte con un suffisso): tutti ai materiali di Melchior.
        for i, s in enumerate(mesh.get_editor_property('static_materials')):
            slot = str(s.get_editor_property('material_slot_name'))
            base_slot = slot if (slot in COLORS or slot in PALETTES) else slot.rsplit('_', 1)[0]
            mesh.set_material(i, material(base_slot))
        eal.delete_directory('/Game/Modelli/Temp')
    eal.save_loaded_asset(mesh)
    for p in task.get_editor_property('imported_object_paths'):
        a = unreal.load_asset(p)
        if a is not None and not isinstance(a, unreal.StaticMesh) and eal.does_asset_exist(p):
            eal.delete_asset(p)
    # L'importatore glTF mette la mesh in <dest>/<file>/StaticMeshes/: la si porta in <dest>/<nome>.
    flat = f'{dest}/{name}'
    if mesh.get_path_name().split('.')[0] != flat:
        if eal.does_asset_exist(flat):
            eal.delete_asset(flat)
        eal.rename_asset(mesh.get_path_name().split('.')[0], flat)
        eal.delete_directory(f'{dest}/{os.path.splitext(os.path.basename(f))[0]}')
        mesh = unreal.load_asset(flat)
    count += 1
    unreal.log_warning(f'Melchior: importato {mesh.get_path_name()} ({len(sm)} materiali, Nanite {"sì" if NANITE else "no"}, '
                       f'{mesh.get_num_lods()} livelli di dettaglio)')
for extra in EXTRA.get(os.path.basename(os.path.normpath(src)), ()):
    material(extra)
# Forme di collisione dei modelli per il simulatore (lette in gioco da FMelObstacleGather).
coll = os.path.join(src, 'collisioni.json')
if os.path.exists(coll):
    out_dir = os.path.join(unreal.Paths.project_content_dir(), 'Modelli')
    os.makedirs(out_dir, exist_ok=True)
    shutil.copy(coll, os.path.join(out_dir, f'collisioni_{os.path.basename(os.path.normpath(src))}.json'))
unreal.log_warning(f'Melchior: {count} modelli importati in {dest}')
