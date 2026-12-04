"""Importa le texture dell'HUD: l'atlante del font Melchior dell'OSD (design/hud/font_melchior.png, da tools/hud/font.py)
come /Game/HUD/T_OsdFont, senza mipmap e non compressa (caratteri a pixel netti, con il canale alfa), e la carta
topografica della stazione di terra (Melchior-dati/hud/carta_zarevlia.png, da tools/hud/carta.py) come /Game/HUD/T_Carta.

Uso: UnrealEditor-Cmd Melchior.uproject -run=pythonscript -script=tools/ue/import_osd_font.py -unattended -nullrhi"""
import os
import unreal

# Due atlanti: quello a pixel per il video analogico e quello in alta definizione per il digitale.
for fname, name in (('font_melchior.png', 'T_OsdFont'), ('font_melchior_hd.png', 'T_OsdFontHD')):
    src = os.path.normpath(os.path.join(unreal.Paths.project_dir(), '..', '..', 'design', 'hud', fname))
    task = unreal.AssetImportTask()
    for k, v in (('filename', src), ('destination_path', '/Game/HUD'), ('destination_name', name), ('automated', True),
                 ('replace_existing', True), ('save', False)):
        task.set_editor_property(k, v)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.load_asset('/Game/HUD/' + name)
    tex.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_UI)
    tex.set_editor_property('filter', unreal.TextureFilter.TF_BILINEAR)
    tex.set_editor_property('never_stream', True)
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    unreal.log_warning(f'Melchior: importato {tex.get_path_name()} ({tex.blueprint_get_size_x()} × {tex.blueprint_get_size_y()})')

# Carta della stazione di terra: compressa, con le mipmap (si guarda a più ingrandimenti).
src = '/media/randolph/Data/Melchior-dati/hud/carta_zarevlia.png'   # fuori dal repository (tools/hud/carta.py)
if os.path.exists(src):
    task = unreal.AssetImportTask()
    for k, v in (('filename', src), ('destination_path', '/Game/HUD'), ('destination_name', 'T_Carta'), ('automated', True),
                 ('replace_existing', True), ('save', False)):
        task.set_editor_property(k, v)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.load_asset('/Game/HUD/T_Carta')
    tex.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_UI)
    tex.set_editor_property('never_stream', True)
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    unreal.log_warning(f'Melchior: importato {tex.get_path_name()} ({tex.blueprint_get_size_x()} × {tex.blueprint_get_size_y()})')
