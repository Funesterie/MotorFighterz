# Inventaire des sources absentes du dépôt

Le code cite ou charge 141 fichiers et dossiers qui ne sont pas dans ce dépôt. `verifier_sources.py` les relève dans le code, puis indique lesquels existent sur le PC. Il est en **lecture seule** : il n'écrit, ne déplace, n'efface et n'envoie rien.

## Lancer le contrôle sur le PC

Python 3.9 ou plus, rien à installer. Laisser le script dans son dossier du dépôt et indiquer le dossier du projet Unreal :

```
python Tools\Inventaire\verifier_sources.py --projet "D:\chemin\du\projet"
```

- `--chercher "D:\Autre dossier"` cherche aussi les absents, par nom, ailleurs sur le disque (option répétable).
- `--detail` liste aussi les fichiers présents de tous les groupes.

Le bilan liste en plus ce que contient réellement `SourceArt/`, les scripts que le code ne cite pas, et les lignes à relire avant une publication (chemin personnel, adresse, mot de passe possible).

## Les sept sources SourceArt citées et absentes

| Fichier | Rôle d'après le code | Cité dans `Source/MotorFighterz/Drag/` |
|---|---|---|
| `SourceArt/Bike/make_bike.py` | enduro et pilote génériques | `MFDragRider.h:29`, `MFBikeTypes.h:23` |
| `SourceArt/Bike/make_supermoto.py` | supermotard, tenue de Djeff | `MFBikeTypes.h:23`, `MFDragRider.cpp:77` et `:85`, `MFGarageSubsystem.cpp:66`, `MFGrenoblePilotMount.cpp:55` |
| `SourceArt/Bike/make_rider_poses.py` | poses des figures | `MFDragRider.h:81` |
| `SourceArt/Beta38/build_beta38.py` | Beta 38 | `MFGarageSubsystem.cpp:55` |
| `SourceArt/Beta38/beta38_manifest.json` | mesures de la Beta 38 (sortie d'échappement) | `MFGarageSubsystem.cpp:64` |
| `SourceArt/Scooters/build_scooters.py` | les scooters | `MFGarageSubsystem.cpp:135`, `MFGrenoblePilotMount.cpp:54` |
| `SourceArt/Cross/build_rm91.py` | Suzuki RM 1991 | `MFGrenoblePilotMount.cpp:55` |

Pour le dernier, le code écrit seulement `Cross/build_rm91.py` : le dossier `SourceArt/` est déduit de la phrase. Les numéros de ligne sont ceux du 22 décembre 2026 ; le script les recalcule à chaque lancement.

## Les autres fichiers absents

| Groupe | Nombre | Que faire |
|---|---|---|
| Données `Content/NossenData/Grenoble/` | 8 | Ne pas ajouter. `Tools/Grenoble` les refait, et une copie est dans `Grenoble-Donnees-ODbL-et-credits.zip` de la release alpha.6. |
| Cache `Tools/Grenoble/cache/` | 9 | **Sauvegarder hors du dépôt en priorité**, voir ci-dessous. |
| Assets du projet, `Content/MotorFighterz/` | 93 | Sauvegarder en privé, avec tout `Content/`. |
| Dossiers sources des pilotes (MetaHuman, équipement Fab) | 4 | Sauvegarder en privé, ne jamais publier. |
| Assets tiers (Fab, Epic) | 20 | Ne jamais ajouter (licences). Garder la liste des packs pour les retélécharger. |

**Le cache est le plus urgent.** Les générateurs demandent la version Overture `2026-12-16.0`. Le 22 décembre 2026, le serveur d'Overture ne gardait que deux versions, celles de novembre et de décembre. Quand celle de décembre sera retirée, un cache perdu ne pourra plus être refait à l'identique.

## Ce qu'il faut ajouter au dépôt

1. Les six scripts et le manifeste ci-dessus, après relecture, et les modules Python qu'ils importent.
2. Les ajouter par leur nom, jamais avec `git add SourceArt` : `.gitignore` n'exclut pas ce dossier, et les `.blend`, textures ou photos de référence partiraient avec.
3. Garder les `.blend` et les textures dans une sauvegarde privée, sur un autre disque que celui du PC.

## Limites

- Le code ne cite que ce que ses auteurs ont noté. Les sources de Vivy (`SM_VivyStunt_Rider`), des sons ou de `Grenoble.blend` ne sont citées nulle part : la partie « Tout ce que contient SourceArt » du bilan sert à les repérer.
- Un fichier « présent » existe sous ce nom ; le script ne vérifie ni son contenu ni sa version.
- Les pistes de radio (`Content/NossenData/Radio`) ne sont pas contrôlées : c'est un pack facultatif publié à part.
