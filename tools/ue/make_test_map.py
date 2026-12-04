"""Crea la mappa di prova /Game/Maps/Prova con sole forme di base del motore (nessun asset di terzi).
Uso (editor senza grafica): UnrealEditor-Cmd Melchior.uproject -run=pythonscript -script=<questo file>
Suolo di 400 × 400 m, luce del sole, cielo, nebbia, punto di partenza, alcuni ostacoli per provare il volo:
edifici, una porta da attraversare, pali di una linea elettrica, un rilievo."""
import unreal

LEVEL = '/Game/Maps/Prova'
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)

if unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
    les.load_level(LEVEL)
    for a in eas.get_all_level_actors():
        eas.destroy_actor(a)
else:
    les.new_level(LEVEL)

def mesh(path):
    return unreal.load_asset(path)

PLANE, CUBE, CYL, SPHERE = (mesh('/Engine/BasicShapes/' + n) for n in ('Plane', 'Cube', 'Cylinder', 'Sphere'))

def shape(m, loc_m, scale, label, rot=(0, 0, 0)):
    """loc_m in metri (Unreal usa centimetri); scale: le forme di base misurano 1 m."""
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(*(v * 100 for v in loc_m)), unreal.Rotator(*rot))
    a.static_mesh_component.set_static_mesh(m)
    a.set_actor_scale3d(unreal.Vector(*scale))
    a.set_actor_label(label)
    return a

shape(PLANE, (0, 0, 0), (400, 400, 1), 'Suolo')
for i, (x, y) in enumerate([(60, 30), (75, 30), (60, 48), (-40, -60)]):
    shape(CUBE, (x, y, 3), (10, 8, 6), f'Edificio_{i + 1}')
# Porta da attraversare: due pilastri e un architrave, luce 4 × 3 m.
shape(CUBE, (40, -10, 2), (0.5, 0.5, 4), 'Porta_sinistra')
shape(CUBE, (40, -5.5, 2), (0.5, 0.5, 4), 'Porta_destra')
shape(CUBE, (40, -7.75, 4.25), (0.5, 5, 0.5), 'Porta_architrave')
# Pali di una linea elettrica ogni 50 m.
for i in range(6):
    shape(CYL, (-150 + 50 * i, 80, 6), (0.4, 0.4, 12), f'Palo_{i + 1}')
# Rilievo: sfera schiacciata e mezza interrata, 40 m di diametro e 12 m d'altezza.
shape(SPHERE, (-90, -120, 0), (40, 40, 24), 'Rilievo')

sun = eas.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 1000), unreal.Rotator(0, -40, -30))
sun.set_actor_label('Sole')
sun.light_component.set_editor_property('atmosphere_sun_light', True)
eas.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0)).set_actor_label('Atmosfera')
sky = eas.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 500))
sky.set_actor_label('Luce_cielo')
sky.light_component.set_editor_property('real_time_capture', True)
eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0)).set_actor_label('Foschia')
eas.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, 0, 50)).set_actor_label('Partenza')

les.save_current_level()
unreal.log('Mappa di prova creata: ' + LEVEL)
