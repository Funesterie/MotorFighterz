"""Contrôle 1:1 en lecture seule. Panneau : Vue 3D > barre latérale (N) > Contrôle 1:1."""
import bpy
from bpy.props import StringProperty
from bpy_extras.io_utils import ExportHelper

from . import analyse, cotes, rapport

# Le résultat reste en mémoire Python et le réglage dans les préférences : rien n'est ajouté au .blend.
_dernier = None


class ControlePreferences(bpy.types.AddonPreferences):
    bl_idname = __package__

    fichier_cotes: StringProperty(name="Cotes", subtype="FILE_PATH",
                                  description="Fichier JSON des cotes de référence (facultatif)")

    def draw(self, context):
        self.layout.prop(self, "fichier_cotes")


class CONTROLE_OT_lancer(bpy.types.Operator):
    bl_idname = "controle_echelle.lancer"
    bl_label = "Contrôler la scène"
    bl_description = "Lit la scène et affiche les écarts, sans rien modifier"

    def execute(self, context):
        global _dernier
        chemin = context.preferences.addons[__package__].preferences.fichier_cotes
        try:
            config = cotes.lire(bpy.path.abspath(chemin)) if chemin else cotes.vide()
        except cotes.ErreurCotes as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        _dernier = analyse.controler(context, config)
        print(rapport.texte(_dernier))
        self.report({"INFO"}, f"Contrôle 1:1 : {rapport.LIBELLES[_dernier['verdict']]}")
        return {"FINISHED"}


class CONTROLE_OT_enregistrer(bpy.types.Operator, ExportHelper):
    bl_idname = "controle_echelle.enregistrer"
    bl_label = "Enregistrer le rapport"
    bl_description = "Écrit le dernier rapport dans un fichier JSON séparé"
    filename_ext = ".json"
    filter_glob: StringProperty(default="*.json", options={"HIDDEN"})

    @classmethod
    def poll(cls, context):
        return _dernier is not None

    def execute(self, context):
        try:
            rapport.ecrire(_dernier, self.filepath)
        except (OSError, ValueError) as e:
            self.report({"ERROR"}, str(e))
            return {"CANCELLED"}
        return {"FINISHED"}


class CONTROLE_PT_panneau(bpy.types.Panel):
    bl_label = "Contrôle 1:1 (lecture seule)"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Contrôle 1:1"

    def draw(self, context):
        col = self.layout.column()
        col.prop(context.preferences.addons[__package__].preferences, "fichier_cotes")
        col.operator("controle_echelle.lancer", icon="VIEWZOOM")
        if _dernier is None:
            return
        col.operator("controle_echelle.enregistrer", icon="FILE_TICK")
        col.label(text=f"{_dernier['scene']} : {rapport.LIBELLES[_dernier['verdict']]}")
        for nom in rapport.CONTROLES:
            constats = [c for c in _dernier["constats"] if c["controle"] == nom]
            boite = self.layout.box()
            boite.label(text=f"{rapport.TITRES[nom]} : {rapport.LIBELLES[_dernier['controles'][nom]]}",
                        icon="CHECKMARK" if not constats else "ERROR")
            for c in constats[:8]:
                boite.label(text=f"{c['objet']} : {c['message']}" if c["objet"] else c["message"])
            if len(constats) > 8:
                boite.label(text=f"… et {len(constats) - 8} autres dans le rapport")


_classes = (ControlePreferences, CONTROLE_OT_lancer, CONTROLE_OT_enregistrer, CONTROLE_PT_panneau)


def register():
    for c in _classes:
        bpy.utils.register_class(c)


def unregister():
    global _dernier
    _dernier = None
    for c in reversed(_classes):
        bpy.utils.unregister_class(c)
