"""Crea una mappa dal terreno esportato da tools/terrain/export_tile.py (un riquadro o la mappa intera): Landscape con
gli strati del materiale, alberi segnaposto, pezze d'acqua, luce e cielo, punto di partenza. Solo forme di base del
motore e materiali nostri (colori, nessuna texture di terzi). La mappa intera usa World Partition: Landscape, alberi e
acqua divisi in parti di ~1 km caricate entro 8 km dal giocatore.

Uso: UnrealEditor-Cmd Melchior.uproject -run=pythonscript -script="<questo file> <file .json del terreno>"
La mappa si chiama /Game/Maps/<nome del terreno, con iniziale maiuscola>."""
import json, os, sys
import unreal

meta_path = sys.argv[-1] if sys.argv[-1].endswith('.json') else '/media/randolph/Data/Melchior-dati/terreno/riquadri/riquadro_01.json'
meta = json.load(open(meta_path))
base = os.path.splitext(meta_path)[0]
name = meta['nome'][0].upper() + meta['nome'][1:]
level = f'/Game/Maps/{name}'
MAT_DIR = '/Game/Terreno/Materiali'

eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

# Colori lineari degli strati (provvisori, senza texture).
LAYER_COLORS = {
    'Coltivi': (0.33, 0.27, 0.12), 'Prato': (0.11, 0.19, 0.06), 'Bosco': (0.05, 0.07, 0.03),
    'Nudo': (0.30, 0.26, 0.20), 'Umido': (0.07, 0.11, 0.07), 'Alveo': (0.09, 0.08, 0.06), 'Sterrato': (0.11, 0.085, 0.06), 'Asfalto': (0.045, 0.045, 0.05),
}
LAYERS = list(LAYER_COLORS)        # strati del materiale del terreno (gli stessi di export_tile.py)


# I materiali si creano solo se mancano (ricrearli a ogni mappa cambierebbe i file nel repository senza motivo);
# MEL_RIFAI_MATERIALI=1 li ricrea, da usare quando cambia la loro definizione qui sotto.
REBUILD = os.environ.get('MEL_RIFAI_MATERIALI') == '1'


def material(name, build):
    path = f'{MAT_DIR}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        if not REBUILD:
            return unreal.load_asset(path)
        unreal.EditorAssetLibrary.delete_asset(path)
    m = tools.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    build(m)
    mel.recompile_material(m)
    unreal.EditorAssetLibrary.save_loaded_asset(m)
    return m


def plain(color, roughness, instanced=False):
    def build(m):
        if instanced:
            # Senza questo flag il gioco (non l'editor) sostituisce il materiale con quello predefinito sulle istanze.
            m.set_editor_property('used_with_instanced_static_meshes', True)
        c = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -400, 0)
        c.set_editor_property('constant', unreal.LinearColor(*color, 1.0))
        mel.connect_material_property(c, '', unreal.MaterialProperty.MP_BASE_COLOR)
        roughness_node(m, roughness)
    return build


def roughness_node(m, roughness):
    r = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 200)
    r.set_editor_property('r', roughness)
    mel.connect_material_property(r, '', unreal.MaterialProperty.MP_ROUGHNESS)


# Texture di dettaglio del suolo (tools/terrain/textures.py): trama per strato e lato della ripetizione.
DETAIL_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(meta_path))), 'texture')
DETAIL_TILE_CM = 400.0
DETAIL_FADE_CM = 15000.0       # oltre 150 m il dettaglio si spegne: niente ripetizione visibile da lontano
LAYER_DETAIL = {'Coltivi': 'righe', 'Prato': 'erba', 'Bosco': 'erba', 'Umido': 'erba', 'Nudo': 'terra', 'Alveo': 'terra',
                'Sterrato': 'terra', 'Asfalto': 'asfalto'}


def detail_texture(name, normal):
    """Importa (solo se manca, o con MEL_RIFAI_MATERIALI=1) una texture di dettaglio, lineare; le normali come tali."""
    kind = 'normali' if normal else 'colore'
    path = f'/Game/Terreno/Texture/T_{name}_{kind}'
    if unreal.EditorAssetLibrary.does_asset_exist(path) and not REBUILD:
        return unreal.load_asset(path)
    task = unreal.AssetImportTask()
    for k, v in (('filename', os.path.join(DETAIL_DIR, f'{name}_{kind}.png')), ('destination_path', '/Game/Terreno/Texture'),
                 ('destination_name', f'T_{name}_{kind}'), ('automated', True), ('replace_existing', True), ('save', False)):
        task.set_editor_property(k, v)
    tools.import_asset_tasks([task])
    t = unreal.load_asset(path)
    t.set_editor_property('srgb', False)
    if normal:
        t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
    unreal.EditorAssetLibrary.save_loaded_asset(t)
    return t


def terrain_material(m):
    """Fusione per pesi degli strati. Ogni strato ha il suo colore (i coltivi dalla texture delle colture, parametri
    Colture, Origine e Lato dell'istanza della mappa) moltiplicato per una trama di dettaglio periodica di 4 m, con le
    sue normali; le righe dei campi seguono la direzione del campo (canale alfa delle colture). Il dettaglio si spegne
    con la distanza."""
    def node(cls, x, y, **props):
        e = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            e.set_editor_property(k, v)
        return e

    def link(a, out, b, inp):
        mel.connect_material_expressions(a, out, b, inp)

    def op(cls, a, b, x, y, out_a='', out_b=''):
        e = node(cls, x, y)
        link(a, out_a, e, 'A')
        link(b, out_b, e, 'B')
        return e

    def const(v, x, y):
        return node(unreal.MaterialExpressionConstant, x, y, r=v)

    shared = unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS
    # Coordinate: posizione nel mondo meno l'angolo nord-ovest della mappa (cm).
    wp = node(unreal.MaterialExpressionWorldPosition, -3200, -300)
    xy = node(unreal.MaterialExpressionComponentMask, -3000, -300, r=True, g=True, b=False, a=False)
    link(wp, '', xy, '')
    org = node(unreal.MaterialExpressionVectorParameter, -3200, -150, parameter_name='Origine', default_value=unreal.LinearColor(0, 0, 0, 0))
    org_xy = node(unreal.MaterialExpressionComponentMask, -3000, -150, r=True, g=True, b=False, a=False)
    link(org, '', org_xy, '')
    rel = op(unreal.MaterialExpressionSubtract, xy, org_xy, -2800, -250)
    side = node(unreal.MaterialExpressionScalarParameter, -2800, -100, parameter_name='Lato', default_value=403200.0)
    uv_map = op(unreal.MaterialExpressionDivide, rel, side, -2600, -250)
    crops = node(unreal.MaterialExpressionTextureSampleParameter2D, -2400, -250, parameter_name='Colture',
                 texture=unreal.load_asset('/Engine/EngineResources/DefaultTexture'))
    link(uv_map, '', crops, 'UVs')
    # Coordinate di dettaglio (ripetizione ogni 4 m) e la loro rotazione nella direzione del campo: φ = −α·π.
    uv = op(unreal.MaterialExpressionDivide, rel, const(DETAIL_TILE_CM, -2800, 0), -2600, 0)
    u = node(unreal.MaterialExpressionComponentMask, -2400, 0, r=True, g=False, b=False, a=False)
    v = node(unreal.MaterialExpressionComponentMask, -2400, 100, r=False, g=True, b=False, a=False)
    link(uv, '', u, '')
    link(uv, '', v, '')
    half = op(unreal.MaterialExpressionMultiply, crops, const(-0.5, -2400, -100), -2200, -100, out_a='A')
    sn = node(unreal.MaterialExpressionSine, -2000, -150)
    cs = node(unreal.MaterialExpressionCosine, -2000, -50)
    link(half, '', sn, '')
    link(half, '', cs, '')
    ru = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, u, cs, -1800, 0), op(unreal.MaterialExpressionMultiply, v, sn, -1800, 100),
            -1600, 0)
    rv = op(unreal.MaterialExpressionSubtract, op(unreal.MaterialExpressionMultiply, v, cs, -1800, 200), op(unreal.MaterialExpressionMultiply, u, sn, -1800, 300),
            -1600, 200)
    uv_rows = op(unreal.MaterialExpressionAppendVector, ru, rv, -1400, 100)
    # Dissolvenza: 1 vicino, 0 oltre DETAIL_FADE_CM.
    depth = node(unreal.MaterialExpressionPixelDepth, -1400, 500)
    fade_lin = op(unreal.MaterialExpressionMultiply, depth, const(1.0 / DETAIL_FADE_CM, -1400, 600), -1200, 500)
    one_minus = node(unreal.MaterialExpressionOneMinus, -1000, 500)
    link(fade_lin, '', one_minus, '')
    fade = node(unreal.MaterialExpressionSaturate, -800, 500)
    link(one_minus, '', fade, '')
    # Campioni delle trame (colore e normali), una volta ciascuna.
    factor, normal = {}, {}
    for k, name in enumerate(('righe', 'erba', 'terra', 'asfalto')):
        coords = uv_rows if name == 'righe' else uv
        y0 = 800 + k * 300
        tc = node(unreal.MaterialExpressionTextureSample, -1200, y0, texture=detail_texture(name, False), sampler_source=shared,
                  sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        tn = node(unreal.MaterialExpressionTextureSample, -1200, y0 + 150, texture=detail_texture(name, True), sampler_source=shared,
                  sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        link(coords, '', tc, 'UVs')
        link(coords, '', tn, 'UVs')
        d = node(unreal.MaterialExpressionLinearInterpolate, -900, y0)
        link(const(0.5, -1000, y0 - 50), '', d, 'A')
        link(tc, 'R', d, 'B')
        link(fade, '', d, 'Alpha')
        factor[name] = op(unreal.MaterialExpressionMultiply, d, const(2.0, -900, y0 + 80), -700, y0)
        n = node(unreal.MaterialExpressionLinearInterpolate, -900, y0 + 150)
        link(node(unreal.MaterialExpressionConstant3Vector, -1000, y0 + 200, constant=unreal.LinearColor(0, 0, 1, 1)), '', n, 'A')
        link(tn, 'RGB', n, 'B')
        link(fade, '', n, 'Alpha')
        normal[name] = n
    blends = []
    for _ in range(2):
        b = node(unreal.MaterialExpressionLandscapeLayerBlend, -300, 0 if not blends else 1200)
        inputs = []
        for layer in LAYERS:
            li = unreal.LayerBlendInput()
            li.set_editor_property('layer_name', layer)
            li.set_editor_property('blend_type', unreal.LandscapeLayerBlendType.LB_WEIGHT_BLEND)
            inputs.append(li)
        b.set_editor_property('layers', inputs)
        blends.append(b)
    color_blend, normal_blend = blends
    for i, layer in enumerate(LAYERS):
        if layer == 'Coltivi':
            base, out = crops, 'RGB'
        else:
            base, out = node(unreal.MaterialExpressionConstant3Vector, -700, -400 + i * 60, constant=unreal.LinearColor(*LAYER_COLORS[layer], 1.0)), ''
        col = op(unreal.MaterialExpressionMultiply, base, factor[LAYER_DETAIL[layer]], -500, -400 + i * 60, out_a=out)
        link(col, '', color_blend, f'Layer {layer}')
        link(normal[LAYER_DETAIL[layer]], '', normal_blend, f'Layer {layer}')
    mel.connect_material_property(color_blend, '', unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(normal_blend, '', unreal.MaterialProperty.MP_NORMAL)
    roughness_node(m, 0.9)


terrain = material('M_Terreno', terrain_material)
material('M_Chioma', plain((0.045, 0.10, 0.03), 0.85, instanced=True))
material('M_Tronco', plain((0.08, 0.05, 0.03), 0.9, instanced=True))
material('M_Acqua', plain((0.015, 0.03, 0.035), 0.06, instanced=True))
orlo_mat = material('M_Orlo', plain(LAYER_COLORS['Coltivi'], 1.0))
material('M_Cemento', plain((0.30, 0.29, 0.27), 0.85, instanced=True))
material('M_Rotaia', plain((0.22, 0.20, 0.18), 0.5, instanced=True))
material('M_Traversina', plain((0.13, 0.125, 0.115), 0.9, instanced=True))
for mat_name, col in meta.get('materiali_edifici', {}).items():     # materiali degli edifici (villages.py)
    material(f'M_Edificio_{mat_name}', plain(tuple(col), 0.85, instanced=True))

# Texture delle colture e istanza del materiale del terreno propria di questa mappa (si rigenerano con la mappa).
side_cm = (meta['vertici'] - 1) * meta.get('passo_m', 1.0) * 100.0
offset_cm = meta.get('spostamento_cm', 0.0)
task = unreal.AssetImportTask()
for k, v in (('filename', os.path.join(os.path.dirname(meta_path), meta['colture'])), ('destination_path', '/Game/Terreno/Mappe'),
             ('destination_name', f'T_Colture_{name}'), ('automated', True), ('replace_existing', True), ('save', False)):
    task.set_editor_property(k, v)
tools.import_asset_tasks([task])
crop_tex = unreal.load_asset(f'/Game/Terreno/Mappe/T_Colture_{name}')
crop_tex.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP)
crop_tex.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
crop_tex.set_editor_property('srgb', True)
unreal.EditorAssetLibrary.save_loaded_asset(crop_tex)
mi_path = f'{MAT_DIR}/MI_Terreno_{name}'
if unreal.EditorAssetLibrary.does_asset_exist(mi_path):
    unreal.EditorAssetLibrary.delete_asset(mi_path)
mi = tools.create_asset(f'MI_Terreno_{name}', MAT_DIR, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
mel.set_material_instance_parent(mi, terrain)
mel.set_material_instance_texture_parameter_value(mi, 'Colture', crop_tex)
mel.set_material_instance_vector_parameter_value(mi, 'Origine', unreal.LinearColor(offset_cm, offset_cm, 0, 0))
mel.set_material_instance_scalar_parameter_value(mi, 'Lato', side_cm)
unreal.EditorAssetLibrary.save_loaded_asset(mi)

wp = bool(meta.get('world_partition', False))
cell_cm = 100000.0 if wp else 0.0          # attori di alberi e acqua per celle di 1 km (streaming)
if unreal.EditorAssetLibrary.does_asset_exist(level):
    unreal.EditorAssetLibrary.delete_asset(level)
les.new_level(level, wp)
if wp:
    n = unreal.MelTerrainLibrary.configure_streaming(int(cell_cm), 800000)
    if n == 0:
        raise RuntimeError('griglia di streaming non trovata')

layers = meta['strati']
files = [f'{base}_{l}.r8' for l in layers]
ok = unreal.MelTerrainLibrary.import_heightmap_tile(base + '.r16', meta['vertici'], meta.get('quad_sezione', 63), meta.get('passo_m', 1.0) * 100.0,
                                                    meta.get('spostamento_cm', 0.0), meta['scala_z'], meta['quota_attore_cm'], 'Terreno',
                                                    f'{mi_path}.MI_Terreno_{name}', layers, files, 2 if wp else 0)
if not ok:
    raise RuntimeError('importazione del riquadro fallita')

# Alberi veri (tools/models/trees.py, importati con tools/ue/import_models.py): sette specie della foresta-steppa in tre varianti,
# fino a 3,5 km. Senza i modelli importati si torna alle forme di base.
TREE_MODELS = [f'/Game/Modelli/Alberi/SM_{sp}_{v}.SM_{sp}_{v}' for sp in ('Pino', 'Quercia', 'Robinia', 'Salice', 'Pioppo', 'Betulla', 'Frassino')
               for v in range(3)]
if os.environ.get('MEL_ALBERI_SEMPLICI') != '1' and all(unreal.EditorAssetLibrary.does_asset_exist(m.split('.')[0]) for m in TREE_MODELS):
    # Celle di 2 km per gli alberi: meno insiemi di istanze da gestire per fotogramma.
    trees = unreal.MelTerrainLibrary.spawn_tree_models(base + '_alberi.csv', TREE_MODELS, 'Alberi', 2 * cell_cm, 350000.0)
else:
    trees = unreal.MelTerrainLibrary.spawn_trees(base + '_alberi.csv', '/Engine/BasicShapes/Cylinder.Cylinder', '/Engine/BasicShapes/Cone.Cone',
                                                 f'{MAT_DIR}/M_Tronco.M_Tronco', f'{MAT_DIR}/M_Chioma.M_Chioma', 'Alberi', cell_cm)

# Acqua: pezze di 16 m alla quota locale di ciascuno specchio d'acqua (un piano unico allagherebbe le valli più basse
# del fiume).
patches = unreal.MelTerrainLibrary.spawn_instances(base + '_acqua.csv', '/Engine/BasicShapes/Plane.Plane', f'{MAT_DIR}/M_Acqua.M_Acqua', 'Acqua', cell_cm)

# Edifici: una lista per forma e materiale (villages.py e export_tile.py). Provvisori, senza collisioni.
parts = 0
models = meta.get('edifici_modelli', [])
if os.environ.get('MEL_EDIFICI_SEMPLICI') != '1' and models and all(unreal.EditorAssetLibrary.does_asset_exist(f"/Game/Modelli/Edifici/SM_{g['modello']}") for g in models):
    # Edifici veri (tools/models/buildings.py): un insieme di istanze per modello, materiali propri del modello.
    for g in models:
        parts += unreal.MelTerrainLibrary.spawn_instances(f"{os.path.dirname(meta_path)}/{g['file']}",
                                                          f"/Game/Modelli/Edifici/SM_{g['modello']}.SM_{g['modello']}", '', 'Edifici', cell_cm, 400000.0)
for g in ([] if parts else meta.get('edifici_csv', [])):
    parts += unreal.MelTerrainLibrary.spawn_instances(f"{os.path.dirname(meta_path)}/{g['file']}", f"/Engine/BasicShapes/{g['forma']}.{g['forma']}",
                                                      f"{MAT_DIR}/M_Edificio_{g['materiale']}.M_Edificio_{g['materiale']}", 'Edifici', cell_cm,
                                                      400000.0)   # 4 km: oltre, nella foschia, una casa è un punto

# Ponti: impalcati (cubi scalati e orientati) e pile (cilindri), in cemento. Provvisori, senza collisioni.
spans = 0
if os.path.exists(base + '_ponti.csv') and os.path.getsize(base + '_ponti.csv') > 0:
    spans = unreal.MelTerrainLibrary.spawn_instances(base + '_ponti.csv', '/Engine/BasicShapes/Cube.Cube', f'{MAT_DIR}/M_Cemento.M_Cemento', 'Ponti', cell_cm)
    unreal.MelTerrainLibrary.spawn_instances(base + '_piloni.csv', '/Engine/BasicShapes/Cylinder.Cylinder', f'{MAT_DIR}/M_Cemento.M_Cemento', 'Pile', cell_cm)


def optional_instances(suffix, mesh, mat, label, cull_cm):
    # Istanze da un CSV facoltativo (vuoto o assente: niente).
    path = base + suffix
    if not os.path.exists(path) or os.path.getsize(path) == 0:
        return 0
    return unreal.MelTerrainLibrary.spawn_instances(path, f'/Engine/BasicShapes/{mesh}.{mesh}', f'{MAT_DIR}/{mat}.{mat}', label, cell_cm, cull_cm)


# Diga di Dovzhanyn (pile massicce e paratoie) e binari: traversine fino a 250 m, rotaie fino a 800 m.
optional_instances('_diga.csv', 'Cube', 'M_Cemento', 'Diga', 0.0)
sleepers = optional_instances('_traversine.csv', 'Cube', 'M_Traversina', 'Traversine', 25000.0)
optional_instances('_rotaie.csv', 'Cube', 'M_Rotaia', 'Rotaie', 80000.0)

sun = eas.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 50000), unreal.Rotator(0, -35, -40))
sun.set_actor_label('Sole')
sun.light_component.set_editor_property('atmosphere_sun_light', True)
atmo = eas.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
atmo.set_actor_label('Atmosfera')
sky = eas.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 30000))
sky.set_actor_label('Luce_cielo')
sky.light_component.set_editor_property('real_time_capture', True)
fog = eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0))
fog.set_actor_label('Foschia')
# Foschia estiva della steppa: copre il limite di caricamento (8 km) e il bordo della mappa. Il colore si somma a quello
# che la foschia prende dall'atmosfera: senza, il terreno lontano diventa una fascia blu più scura del cielo all'orizzonte.
fog_c = fog.get_editor_property('component')
fog_c.set_editor_property('fog_density', 0.025)
fog_c.set_editor_property('fog_inscattering_luminance', unreal.LinearColor(0.32, 0.35, 0.4, 1.0))
fog_c.set_editor_property('start_distance', 150000.0)   # da 1,5 km: il suolo vicino al drone resta nitido e saturo
# Orlo: piano di ~200 km sotto il punto più basso della mappa, del colore dei campi. Oltre il bordo della mappa il cielo
# disegnerebbe il "suolo" dell'atmosfera (una fascia blu che la foschia non copre); il piano invece si stempera nella
# foschia come il terreno lontano.
centre = offset_cm + side_cm / 2
orlo = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(centre, centre, meta['quota_min_m'] * 100.0 - 1000.0))
orlo.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Plane'))
orlo.static_mesh_component.set_material(0, orlo_mat)
orlo.static_mesh_component.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
orlo.static_mesh_component.set_editor_property('cast_shadow', False)
orlo.set_actor_scale3d(unreal.Vector(200000.0, 200000.0, 1.0))
orlo.set_actor_label('Orlo')
if wp:
    # Luce, cielo e foschia sempre caricati, non a celle.
    for a in (sun, sky, atmo, fog, orlo):
        a.set_editor_property('is_spatially_loaded', False)
p = meta['partenza']
eas.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(p['x_cm'], p['y_cm'], p['z_cm'])).set_actor_label('Partenza')

les.save_current_level()
unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)  # con World Partition gli attori stanno in pacchetti propri
unreal.log_warning(f'Melchior: mappa {level} creata dal riquadro {meta["nome"]} con {trees} alberi, {patches} pezze d\'acqua, {spans} campate di ponti, {sleepers} traversine e {parts} parti di {meta.get("edifici", 0)} edifici')
