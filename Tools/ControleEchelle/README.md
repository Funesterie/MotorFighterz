# Contrôle échelle 1:1

Add-on Blender (4.2 ou plus récent) qui contrôle une scène à l'échelle 1 unité = 1 mètre. Il lit la scène et signale les écarts. Il ne corrige rien, ne sélectionne rien et n'enregistre jamais le `.blend`.

## Lancer

**Sans rien installer**, depuis ce dossier :

```
blender --background Grenoble.blend --python lancer_controle.py -- --cotes cotes_grenoble.json --rapport rapport.json
```

Le script calcule l'empreinte SHA-256 du `.blend` avant et après, et échoue si elle a changé. Le contrôle porte sur la version enregistrée sur le disque.

| Code | Sens |
|---|---|
| 0 | conforme |
| 1 | écarts, ou points à vérifier |
| 2 | incomplet : rien de faux trouvé, mais tout n'a pas pu être contrôlé |
| 3 | échec de l'outil (fichier de cotes invalide, par exemple) |

**Dans l'interface** : construire le paquet, l'installer par *Édition > Préférences > Extensions > Installer depuis le disque*, puis ouvrir l'onglet *Contrôle 1:1* de la barre latérale (touche N) de la vue 3D.

```
blender --command extension build --source-dir controle_echelle
```

## Remplir le fichier de cotes

`cotes_grenoble.json` contient cinq cotes, mais leurs `objets` sont vides : les noms utilisés dans `Grenoble.blend` ne sont pas connus ici. Tant qu'ils manquent, la cote sort « non vérifié ». Pour trouver les noms :

```
blender --background Grenoble.blend --python lancer_controle.py -- --lister perret
```

- `sol.objets` : terrain et chaussées. Les jokers `*` et `?` sont acceptés partout, sauf pour une `distance`. Sans sol déclaré, le contrôle du sol n'est pas fait, et le rapport propose les cinq plus grands objets.
- `sol.ignorer` : objets volontairement en l'air.
- `materiau` ou `groupe_sommets` : limite une cote à une partie d'un objet, comme une façade dans un immeuble d'un seul tenant.
- `valeur` et `tolerance` sont en mètres. Une clé inconnue ou une valeur invalide arrête l'outil.

| `type` | Mesure |
|---|---|
| `hauteur`, `etendue_x`, `etendue_y`, `etendue_z` | étendue selon un axe du monde, tous les objets de la cote réunis |
| `longueur`, `largeur` | côtés du plus petit rectangle horizontal, quelle que soit l'orientation de la façade |
| `diametre` | plus grande distance horizontale |
| `distance` | entre les origines de deux objets nommés exactement |

Une `longueur` prend tout ce qui dépasse : une corniche ou une enseigne dans la sélection l'allonge.

## Ce qui est contrôlé

- **Unités** : système métrique et `Unit Scale` à 1, dans toutes les scènes du fichier.
- **Échelles** : non appliquées, négatives, nulles, ou héritées d'un parent.
- **Normales** : volumes fermés retournés, faces voisines opposées, bâtiments sans plancher probablement retournés, surfaces à plat tournées vers le bas. Le rapport donne le centre des cinq plus grandes parties fautives.
- **Sol** : objets à plus de 0,30 m du sol sans appui, objets entièrement enterrés, coordonnées à plus de 20 km de l'origine. Un balcon qui touche un immeuble posé est considéré comme tenu.
- **Cotes** : mesures comparées au fichier de référence.

## Limites

- Les seuils et les tolérances sont des choix de départ, à calibrer sur la vraie carte.
- Un mur sans épaisseur ou un bassin ouvert vers le haut n'a pas de bon côté déductible : il sort « non vérifié ».
- Une cavité ou un dôme de ciel, dont les normales vont légitimement vers l'intérieur, sort en erreur. Le dessous d'un balcon fait d'une simple face sort en avertissement.
- Un objet posé d'un côté et dans le vide de l'autre, sur une pente, n'est pas signalé.
- Les objets masqués ou exclus ne sont pas évalués, et le rapport en donne la liste.
- Les modificateurs sont lus tels que réglés pour la vue 3D, pas pour le rendu.
- L'outil ne dit rien du droit de circuler à moto.

## Tests

```
blender --background --factory-startup --python tests/test_controle.py
```

Les scènes de test sont toutes inventées. L'outil n'a jamais tourné sur `Grenoble.blend`.
