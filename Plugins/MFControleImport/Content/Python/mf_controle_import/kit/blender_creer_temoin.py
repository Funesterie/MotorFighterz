"""À exécuter dans un NOUVEAU fichier Blender non enregistré, jamais dans Grenoble.blend.
Renseigner DOSSIER, puis lancer depuis l'éditeur de texte. Script livré sans avoir été exécuté."""
import bpy, json, os
from mathutils import Matrix

DOSSIER = r"C:\chemin\controle-blender-unreal"
NOM = "SM_GRE_TEMOIN"

if bpy.data.filepath:
    raise RuntimeError("Fichier déjà enregistré : ouvrir un nouveau fichier vide avant de continuer.")
with open(os.path.join(DOSSIER, "temoin_reference.json"), encoding="utf-8") as h:
    ref = json.load(h)

unites = bpy.context.scene.unit_settings
unites.system, unites.scale_length = 'METRIC', 1.0

def objet(nom, solides):
    v, f = [], []
    for s in solides:
        b = len(v)
        v += s
        f += [[b + i for i in q] for q in ref["faces"]]
    mesh = bpy.data.meshes.new(nom)
    mesh.from_pydata(v, [], f)
    if mesh.validate(verbose=True):
        raise RuntimeError("Géométrie corrigée par Blender : témoin invalide.")
    mesh.update()
    o = bpy.data.objects.new(nom, mesh)
    bpy.context.collection.objects.link(o)
    return o

solides = list(ref["solides_blender_m"].values())
objets = [objet(NOM, solides)]
objets += [objet("UCX_%s_%02d" % (NOM, i), [s]) for i, s in enumerate(solides, 1)]
bpy.context.view_layer.update()

bpy.ops.object.select_all(action='DESELECT')
for o in objets:
    if o.matrix_world != Matrix.Identity(4):
        raise RuntimeError("Transformation non neutre : " + o.name)
    o.select_set(True)
bpy.context.view_layer.objects.active = objets[0]

bpy.ops.export_scene.fbx(
    filepath=os.path.join(DOSSIER, NOM + ".fbx"),
    use_selection=True, object_types={'MESH'},
    global_scale=1.0, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS',
    axis_forward='-Z', axis_up='Y', use_space_transform=True, bake_space_transform=False,
    mesh_smooth_type='FACE', use_triangles=True, use_tspace=False,
    use_mesh_modifiers=True, bake_anim=False)
print("Témoin exporté. Version de Blender :", bpy.app.version_string)
