# MFControleImport

Plugin **éditeur** pour Unreal Engine 5.9. Il automatise les mesures du [protocole Blender vers Unreal](Content/Python/mf_controle_import/kit/protocole.md) sur le lot témoin `SM_GRE_TEMOIN`, puis écrit un rapport lisible.

> **Statut au 22 décembre 2026.** Le plugin n'a **jamais été chargé dans Unreal**. Seuls les calculs et les rapports ont été testés, avec un faux module `unreal`. Le premier essai réel se fait sur le PC.

## Ce qu'il contrôle

| Rubrique | Contrôle |
|---|---|
| Ancres | position de A, B, C et D |
| Échelle et axes | 32 sommets, distances entre ancres, dimensions |
| Miroir | signe du déterminant, pour le maillage seul puis avec l'échelle de l'acteur |
| Normales | écart à 1° près, triangles, enroulement homogène |
| Collisions | quatre coques UCX, huit tracés en collision simple et complexe |
| Double conversion | échelle de l'acteur, Build Scale, erreur masquée par l'acteur, décalage compté deux fois |
| Conditions | aucun autre objet sur les tracés, aucun paquet marqué modifié par la mesure |

Un contrôle qui n'a pas pu être fait est noté `NON ÉVALUÉ` et empêche le verdict `CONFORME`.

## Lecture seule

Le plugin n'importe, ne déplace, ne crée et n'enregistre aucun asset ni acteur. Il compare aussi la liste des paquets modifiés avant et après chaque mesure. Il écrit uniquement dans `Saved/ControleImport/`.

L'import du témoin, le réimport et le déplacement de l'acteur restent donc à faire à la main, dans un niveau vide.

## Installer sur le PC

Il n'y a pas de C++ : rien à compiler. Dans PowerShell, avec les bons chemins :

```powershell
$Projet = "C:\chemin\MotorFighterz"
$Clone  = "$env:TEMP\MFControleImport"
git clone --depth 1 --branch claude/project-thread-lo2ql0 https://github.com/Funesterie/MotorFighterz.git $Clone
Copy-Item -Recurse "$Clone\Plugins\MFControleImport" "$Projet\Plugins\MFControleImport"
```

Après fusion, remplacer le nom de la branche par `main`.

Tests sans Unreal (Python 3.8 ou plus récent) :

```powershell
python "$Projet\Plugins\MFControleImport\Tests\test_controle_import.py"
```

Ouvrir l'éditeur avec le plugin, sans toucher au `.uproject` :

```powershell
& "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" "$Projet\MotorFighterz.uproject" -EnablePlugins=MFControleImport
```

Si le menu **Outils > Contrôle d'import** n'apparaît pas, activer le plugin dans **Édition > Plugins** et redémarrer. Cette méthode ajoute une ligne au `.uproject`, à ne pas enregistrer dans Git.

## Lancer la campagne

Fabriquer d'abord le FBX : étape 2 du protocole. Copier le dossier `kit` hors du projet avant de renseigner `DOSSIER` dans `blender_creer_temoin.py`. Importer ensuite avec les réglages de l'étape 3.

Avant chaque phase, ne garder dans le niveau vide **qu'un seul acteur** : celui de l'asset mesuré, en (0, 0, 0), rotation 0, échelle 1.

| Phase | À préparer | Commande (console, mode Cmd) |
|---|---|---|
| 1 | import dans `/Game/_Controle` | `py import mf_controle_import as c; c.lancer("import")` |
| 2 | réimport du même FBX, mêmes options | `py import mf_controle_import as c; c.lancer("reimport")` |
| 3 | copie dans `/Game/_Controle/Neg_Echelle`, Import Uniform Scale = 100 | `py import mf_controle_import as c; c.lancer("neg_echelle")` |
| 4 | copie dans `/Game/_Controle/Neg_Axe`, Force Front XAxis activé | `py import mf_controle_import as c; c.lancer("neg_axe")` |
| 5 | acteur du premier asset en (20000 ; −30000 ; 1200) | `py import mf_controle_import as c; c.lancer("decalage")` |
| Bilan | rien | `py import mf_controle_import as c; c.bilan()` |

Le menu **Outils > Contrôle d'import** lance les mêmes phases et affiche le verdict. Pour un autre emplacement : `c.lancer("import", asset="/Game/Autre/SM_GRE_TEMOIN")`.

## Lire le résultat

| Verdict | Sens |
|---|---|
| `CONFORME` | tous les contrôles de la phase passent |
| `NON CONFORME` | au moins un contrôle échoue ou n'a pas pu être évalué |
| `CONTRÔLE NÉGATIF RÉUSSI` | la copie volontairement fausse est refusée pour la bonne raison |
| `CONTRÔLE NÉGATIF RATÉ` | l'erreur attendue n'a pas été trouvée : ne pas se fier aux autres verdicts |
| `MESURE IMPOSSIBLE` | la mesure s'est arrêtée ; la cause et la trace sont dans le rapport |

Le bilan refuse une campagne où une phase manque, précède le premier import, ou utilise une autre version d'Unreal ou un autre importeur. Trois points restent à confirmer à la main : le réimport réel, la visibilité des faces et la note des réglages.

## À surveiller au premier essai

- L'ordre des champs de `HitResult.to_tuple()` vient de la documentation 5.1. Si l'impact lu sort du tracé, la mesure s'arrête au lieu de donner un faux résultat.
- `-EnablePlugins` n'a pas été essayé sur ce projet.
- Le plugin contrôle le lot témoin, pas les vrais lots de Grenoble.

## Le kit

Les fichiers de `Content/Python/mf_controle_import/kit/` sont des copies exactes du kit de contrôle du 22 décembre 2026. La géométrie, les tracés, les tolérances et le verdict de base viennent de là. `mesure.py` remplace le script `unreal_mesurer_temoin.py` cité par le protocole.
