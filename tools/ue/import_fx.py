"""Importa la texture degli effetti e crea il materiale delle particelle (design/13).

M_Particella (sbuffo) e M_Anello (onda d'urto a terra): semitrasparenti, non illuminati, a due facce, per istanze. Cinque dati per istanza: 0 opacità, 1 calore
(0 fumo scuro, 1 fuoco che emette luce), 2 polvere (0 fumo, 1 colore della terra), 3 luce dell'ambiente (1 giorno, quasi 0 notte: il materiale
non è illuminato, quindi il buio glielo dice il gioco), 4 riverbero arancione di un fuoco vicino.

Uso: UnrealEditor-Cmd <progetto> -run=pythonscript -script="import_fx.py <cartella con le texture>"."""
import os, sys
import unreal

src = sys.argv[-1]
DEST = '/Game/Effetti'
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

def texture(name):
    task = unreal.AssetImportTask()
    for k, v in (('filename', os.path.join(src, name + '.png')), ('destination_path', DEST), ('destination_name', name), ('automated', True),
                 ('replace_existing', True), ('save', True)):
        task.set_editor_property(k, v)
    tools.import_asset_tasks([task])
    tex = unreal.load_asset(f'{DEST}/{name}')
    tex.set_editor_property('srgb', False)
    tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_GRAYSCALE)
    eal.save_loaded_asset(tex)
    return tex


def particle_material(name, tex):
    path = f'{DEST}/{name}'
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    m = tools.create_asset(name, DEST, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('two_sided', True)
    m.set_editor_property('used_with_instanced_static_meshes', True)

    def node(cls, x, y, **props):
        n = mel.create_material_expression(m, cls, x, y)
        for k, v in props.items():
            n.set_editor_property(k, v)
        return n

    def colour(x, y, r, g, b):
        return node(unreal.MaterialExpressionConstant3Vector, x, y, constant=unreal.LinearColor(r, g, b, 1.0))

    t = node(unreal.MaterialExpressionTextureSample, -900, 0, texture=tex, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    alpha = node(unreal.MaterialExpressionPerInstanceCustomData, -900, 260, data_index=0, const_default_value=1.0)
    heat = node(unreal.MaterialExpressionPerInstanceCustomData, -900, 360, data_index=1, const_default_value=0.0)
    dust = node(unreal.MaterialExpressionPerInstanceCustomData, -900, 460, data_index=2, const_default_value=0.0)
    # Opacità: texture × dato dell'istanza.
    op = node(unreal.MaterialExpressionMultiply, -500, 200)
    mel.connect_material_expressions(t, 'R', op, 'A')
    mel.connect_material_expressions(alpha, '', op, 'B')
    mel.connect_material_property(op, '', unreal.MaterialProperty.MP_OPACITY)
    # Colore: dal fumo scuro alla polvere, poi al fuoco (che emette: valori ben oltre 1).
    smoke = colour(-900, 600, 0.045, 0.043, 0.042)
    earth = colour(-900, 720, 0.30, 0.25, 0.17)
    fire = colour(-900, 840, 22.0, 7.5, 1.2)
    l1 = node(unreal.MaterialExpressionLinearInterpolate, -600, 620)
    mel.connect_material_expressions(smoke, '', l1, 'A')
    mel.connect_material_expressions(earth, '', l1, 'B')
    mel.connect_material_expressions(dust, '', l1, 'Alpha')
    l2 = node(unreal.MaterialExpressionLinearInterpolate, -350, 620)
    # Fumo e polvere prendono la luce dell'ambiente (dato 3) e il riverbero del fuoco vicino (dato 4).
    light = node(unreal.MaterialExpressionPerInstanceCustomData, -900, 960, data_index=3, const_default_value=1.0)
    glow = node(unreal.MaterialExpressionPerInstanceCustomData, -900, 1060, data_index=4, const_default_value=0.0)
    lit = node(unreal.MaterialExpressionMultiply, -500, 760)
    mel.connect_material_expressions(l1, '', lit, 'A')
    mel.connect_material_expressions(light, '', lit, 'B')
    ember = colour(-900, 1160, 0.30, 0.105, 0.022)
    warm = node(unreal.MaterialExpressionMultiply, -500, 900)
    mel.connect_material_expressions(ember, '', warm, 'A')
    mel.connect_material_expressions(glow, '', warm, 'B')
    both = node(unreal.MaterialExpressionAdd, -420, 820)
    mel.connect_material_expressions(lit, '', both, 'A')
    mel.connect_material_expressions(warm, '', both, 'B')
    mel.connect_material_expressions(both, '', l2, 'A')
    mel.connect_material_expressions(fire, '', l2, 'B')
    mel.connect_material_expressions(heat, '', l2, 'Alpha')
    mel.connect_material_property(l2, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(m)
    eal.save_loaded_asset(m)
    return m


# Sbuffo per fumo, fuoco, polvere e lampo; anello per l'onda d'urto a terra. Stesso materiale, texture diversa.
for tex_name, mat_name in (('T_Sbuffo', 'M_Particella'), ('T_Anello', 'M_Anello')):
    m = particle_material(mat_name, texture(tex_name))
    unreal.log_warning(f'Melchior: effetti importati: {tex_name} e {m.get_path_name()}')
