"""Materiali per il tempo atmosferico visibile (fase W5): gocce di pioggia e fiocchi di neve come istanze attorno alla
telecamera (UMelWorldSubsystem). Crea /Game/Meteo/M_Pioggia e /Game/Meteo/M_Neve, non illuminati.

Uso: UnrealEditor-Cmd Melchior.uproject -run=pythonscript -script=tools/ue/make_weather_assets.py -unattended -nullrhi"""
import unreal

DIR = '/Game/Meteo'
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def unlit(name, colour, opacity):
    path = f'{DIR}/{name}'
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    m = tools.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property('used_with_instanced_static_meshes', True)
    m.set_editor_property('two_sided', True)
    c = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -400, 0)
    c.set_editor_property('constant', unreal.LinearColor(*colour, 1.0))
    mel.connect_material_property(c, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if opacity < 1.0:
        m.set_editor_property('blend_mode', unreal.BlendMode.BLEND_TRANSLUCENT)
        o = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -400, 200)
        o.set_editor_property('r', opacity)
        mel.connect_material_property(o, '', unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(m)
    unreal.EditorAssetLibrary.save_asset(path)
    unreal.log(f'Melchior: creato {path}')


unlit('M_Pioggia', (0.55, 0.6, 0.66), 0.35)   # strisce grigio-azzurre semitrasparenti
unlit('M_Neve', (0.95, 0.96, 1.0), 1.0)       # fiocchi bianchi pieni
