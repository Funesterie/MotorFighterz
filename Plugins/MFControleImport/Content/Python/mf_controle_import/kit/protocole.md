# Grenoble : plan de contrôle Blender vers Unreal

Protocole pour Coco, rédigé le 22 décembre 2026 pour Unreal Engine 5.9.

**Statut.** Ni Blender ni Unreal n'ont été lancés et aucun import n'a été fait. Toutes les valeurs sont synthétiques et ne décrivent aucun lieu réel de Grenoble. Seul `controle_temoin.py` a été exécuté, sur des mesures simulées. Les scripts Blender et Unreal restent à éprouver sur le PC.

## 1. La règle à vérifier

| | Blender | Unreal |
|---|---|---|
| Unité | 1 unité = 1 m | 1 unité = 1 cm [E1] |
| X | Est | Est |
| Y | Nord | **Sud** |
| Z | Haut | Haut |
| Repère | main droite | main gauche [E2] |

**Position :** `X = 100 × Est`, `Y = −100 × Nord`, `Z = 100 × Haut`.
**Normale :** `(nx, ny, nz)` devient `(nx, −ny, nz)`, sans facteur 100.

Cette conversion doit avoir lieu **une seule fois, à l'import**. Il ne faut donc aucune échelle 100, aucune échelle négative et aucune rotation de compensation dans Blender, dans les réglages d'import ou sur l'acteur.

## 2. Le lot témoin

Un seul maillage, `SM_GRE_TEMOIN`, contient quatre solides fermés. Son origine est (0, 0, 0) et ses transformations sont neutres.

| Solide | Est (m) | Nord (m) | Haut (m) | Ce qu'il révèle |
|---|---|---|---|---|
| Dalle | −10 à 70 | −5 à 55 | −0,5 à 0 | échelle, miroir |
| Bordure | 0 à 30 | 5 à 5,3 | 0 à 0,14 | petites hauteurs |
| Bâtiment | 10 à 22 | 30 à 38 | 0 à 9 | hauteur, murs |
| Rampe | 40 à 60 | 10 à 16 | 0 à `0,2 + 0,10 (E − 40) + 0,05 (N − 10)` | normale inclinée sur deux axes |

Quatre collisions convexes, `UCX_SM_GRE_TEMOIN_01` à `_04`, reprennent exactement ces solides.

### Ancres

| Ancre | Sommet | Blender E, N, H (m) | Unreal X, Y, Z attendu (cm) |
|---|---|---|---|
| A | bordure | 0 ; 5 ; 0,14 | 0 ; −500 ; 14 |
| B | rampe | 60 ; 16 ; 2,5 | 6000 ; −1600 ; 250 |
| C | bâtiment | 10 ; 38 ; 9 | 1000 ; −3800 ; 900 |
| D (témoin) | dalle | −10 ; −5 ; 0 | −1000 ; 500 ; 0 |

A, B et C ne sont pas alignées : leur triangle mesure 968,94 m². Trois points définissent toutefois un plan, et une symétrie par rapport à ce plan les laisserait en place. D, hors du plan, lève cette ambiguïté.

| Distance | AB | AC | BC | AD | BD | CD |
|---|---|---|---|---|---|---|
| Unreal (cm) | 6104,564 | 3560,196 | 5501,136 | 1414,283 | 7312,489 | 4827,007 |

Le déterminant `det(B−A, C−A, D−A)` vaut **+4622,4 m³** dans Blender et **−4,6224 × 10⁹ cm³** dans Unreal. Un signe positif dans Unreal indique un miroir. Les distances seules ne le montrent pas.

**Boîte englobante attendue dans Unreal :** minimum (−1000 ; −5500 ; −50), maximum (7000 ; 500 ; 900), soit 8000 × 6000 × 950 cm.

**Normale du dessus de la rampe :** Blender (−0,099381 ; −0,049690 ; 0,993808), Unreal (−0,099381 ; **+0,049690** ; 0,993808).

## 3. Exécution

### Étape 1 : vérifier le contrôleur

    python controle_temoin.py autotest

Toutes les lignes doivent commencer par `OK`.

### Étape 2 : créer et exporter dans Blender

1. Ouvrir un **nouveau fichier vide**, jamais `Grenoble.blend`. Le script refuse un fichier déjà enregistré.
2. Renseigner `DOSSIER` dans `blender_creer_temoin.py`, puis l'exécuter.
3. Noter la version de Blender.

| Réglage FBX | Valeur | Raison |
|---|---|---|
| Unité de scène | Metric, Unit Scale 1.0 | 1 unité = 1 m |
| Scale | 1.0 | aucun facteur ajouté |
| Apply Unit | activé | unité prise en compte |
| Apply Scalings | FBX Units Scale | l'unité est portée par le fichier, pas par l'objet [B1] |
| Forward / Up | −Z / Y | valeurs par défaut [B1] |
| Use Space Transform | activé | valeur par défaut [B1] |
| Apply Transform | **désactivé** | option signalée comme expérimentale [B1] |
| Smoothing | Face | arêtes nettes |
| Triangulate Faces | activé | Epic conseille de trianguler avant l'import [E3] |

### Étape 3 : importer dans Unreal

Travailler dans `/Game/_Controle`, avec un niveau vide.

| Réglage d'import | Valeur |
|---|---|
| Convert Scene | activé |
| Force Front XAxis | **désactivé** |
| Convert Scene Unit | activé |
| Import Uniform Scale | 1.0 |
| Import Translation / Rotation | 0 ; 0 ; 0 |
| Transform Vertex to Absolute | activé |
| Bake Pivot in Vertex | désactivé |
| Normal Import Method | Import Normals |
| Auto Generate Collision | **désactivé** |
| One Convex Hull per UCX | activé |
| Combine Meshes, Nanite | désactivés |

Ces noms viennent de la page FBX d'Epic [E4], sauf Combine Meshes et Nanite. La page Interchange [E5] présente d'autres noms, dont *Offset Uniform Scale* et *Import Collision According to Mesh Name*. Elle ne cite pas les trois options de conversion.

**Noter l'importeur utilisé.** La valeur de `Interchange.FeatureFlags.Import.FBX` dans la console indique si Interchange est actif pour le FBX [E6]. Il faut valider l'importeur qui servira ensuite à la carte, et recommencer le témoin si cet importeur change.

### Étape 4 : mesurer

1. Activer les plugins *Python Editor Script Plugin* et *Procedural Mesh Component*.
2. Poser un seul acteur témoin en (0, 0, 0), rotation 0, échelle 1. Laisser le reste du niveau vide.
3. Renseigner `DOSSIER` et `ASSET` dans `unreal_mesurer_temoin.py`, puis l'exécuter.
4. Lancer `python controle_temoin.py verifier mesure_unreal.json`.
5. Dans l'éditeur, avec un matériau **non** Two Sided, vérifier que toutes les faces extérieures sont visibles.

Si le script Unreal échoue, relever à la main la boîte englobante, les ancres et les tracés ci-dessous. Ce relevé réduit ne contrôle pas toutes les normales.

### Étape 5 : contrôler les collisions

Le script fait chaque tracé deux fois : collision simple (les coques UCX) et collision complexe (les triangles) [E7].

| Tracé | De (cm) | À (cm) | Impact attendu (cm) | Normale |
|---|---|---|---|---|
| T1 dalle | 500 ; −2000 ; 2000 | 500 ; −2000 ; −2000 | Z = 0 | 0 ; 0 ; 1 |
| T2 toit | 1600 ; −3400 ; 2000 | 1600 ; −3400 ; −2000 | Z = 900 | 0 ; 0 ; 1 |
| T3 rampe | 5000 ; −1300 ; 2000 | 5000 ; −1300 ; −2000 | Z = 135 | celle de la rampe |
| T4 bordure | 1500 ; −515 ; 2000 | 1500 ; −515 ; −2000 | Z = 14 | 0 ; 0 ; 1 |
| T5 entre les coques | 3500 ; −2000 ; 2000 | 3500 ; −2000 ; −2000 | Z = 0 | 0 ; 0 ; 1 |
| T6 mur ouest | 0 ; −3400 ; 450 | 4000 ; −3400 ; 450 | X = 1000 | −1 ; 0 ; 0 |
| T7 mur sud | 1600 ; 0 ; 450 | 1600 ; −5000 ; 450 | Y = −3000 | 0 ; 1 ; 0 |
| T8 côté miroir | 500 ; 2000 ; 2000 | 500 ; 2000 ; −2000 | **aucun impact** | sans objet |

T5 détecte une enveloppe unique qui recouvrirait tout le lot : l’impact serait alors vers 643 cm.

### Étape 6 : prouver l'absence de double conversion

1. **Réimport.** Réimporter le même FBX sans changer les options, puis refaire l'étape 4. Le résultat doit rester conforme.
2. **Contrôle négatif d'échelle.** Importer une copie dans `/Game/_Controle/Neg_Echelle` avec Import Uniform Scale = 100. Le contrôleur doit répondre `NON CONFORME`, échelle x100.
3. **Contrôle négatif d'axe.** Importer une copie dans `/Game/_Controle/Neg_Axe` avec Force Front XAxis activé. Il doit répondre `NON CONFORME`, rotation autour de la verticale.

Pour chaque copie, adapter `ASSET` et ne garder dans le niveau que l'acteur de cette copie. Si un contrôle négatif passe comme conforme, l'option n'a pas été appliquée ou la mesure porte sur le mauvais asset : le résultat positif n'est alors pas fiable.

| Symptôme | Cause probable |
|---|---|
| Boîte de 800 000 cm en X | facteur 100 appliqué deux fois |
| Boîte de 80 cm en X | unité jamais convertie |
| Y de −500 à 5500 | inversion de Y absente ou appliquée deux fois |
| Boîte de 6000 × 8000 cm | rotation de 90°, souvent Force Front XAxis |
| Hauteur portée par Y | axe vertical non converti |
| Apparence juste, mais échelle d'acteur ≠ 1 | erreur d'import masquée par l'acteur |

### Étape 7 : contrôler le décalage d'un lot

Déplacer l'acteur témoin comme si son origine était à E = 200 m, N = 300 m, H = 12 m. Sa position Unreal doit être **(20000 ; −30000 ; 1200)**.

L'ancre A doit alors se trouver en **(20000 ; −30500 ; 1214)** dans le monde. Si elle est en (40000 ; −60500 ; 2414), le décalage est compté deux fois : dans les sommets et dans l'acteur. Remettre ensuite l'acteur à zéro.

## 4. Tolérances

| Mesure | Tolérance | Justification |
|---|---|---|
| Sommet, par axe | 0,01 cm | En float32, le pas est de 0,0005 cm vers 7000 cm. La marche de 14 cm reste 1400 fois plus grande que la tolérance. |
| Distance entre ancres | 0,04 cm | Borne de deux erreurs de 0,01 cm par axe : 2 × √3 × 0,01 = 0,035 cm. |
| Normale | 1° | Un stockage sur 8 bits donne jusqu'à 0,39° d'écart (calcul simulé). Une erreur de signe Y sur la rampe donne 5,70°. |
| Impact de collision | 0,5 cm | Choix de projet : marge pour le moteur physique, et 28 fois moins que la bordure. À resserrer après la première mesure. |
| Acteur et Build Scale | 0,0001 | Ces valeurs sont saisies exactement ; la marge ne couvre que l'affichage. |
| Triangles, coques | exact | 48 triangles et 4 coques. |

**Limite pour les vrais lots.** Garder les sommets à moins de 650 m environ de l'origine du lot : le pas float32 y reste sous 0,004 cm. Ne jamais exporter des coordonnées Lambert-93 brutes. Vers 6 400 000 m, le pas float32 est de 0,5 m. Il faut soustraire une origine locale entière, la noter, puis la remettre une seule fois sur l'acteur.

## 5. Critère d'acceptation

Le passage est validé si :

- [ ] l'autotest est entièrement `OK` ;
- [ ] le premier import et le réimport sont `CONFORME` ;
- [ ] les deux contrôles négatifs sont `NON CONFORME` pour la raison attendue ;
- [ ] les faces extérieures sont visibles avec un matériau simple face ;
- [ ] le décalage de l'étape 7 est exact à 0,01 cm près ;
- [ ] les versions, l'importeur et les options sont notés.

Au premier échec, ne pas compenser sur l'acteur. Corriger l'export ou l'import, supprimer l'asset témoin, puis reprendre à l'étape 2. Refaire le témoin après tout changement de version, d'importeur ou de préréglage.

## 6. Ce qui reste à confirmer sur le PC

- Le sens final des axes est **déduit** des réglages documentés. Epic ne donne pas de formule Est/Nord/Haut dans les pages lues. C'est ce que le témoin doit prouver.
- Les API Python consultées sont documentées pour les versions 5.1 à 5.8, pas pour la 5.9. La signature de `line_trace_single` et l'ordre de `to_tuple()` n'ont pas pu être vérifiés dans la documentation.
- La page Interchange qualifie encore le FBX d'expérimental [E6], alors que les notes de la 5.9 parlent d'un importeur FBX « Legacy » [E8]. L'importeur actif par défaut est donc à constater dans l'éditeur.

## 7. Sources officielles

Consultées le 22 décembre 2026, parfois sous forme de copie récente.

- [B1] Blender, API Python, [export FBX](https://docs.blender.org/api/current/bpy.ops.export_scene.html)
- [B2] Blender, manuel, [unités de scène](https://docs.blender.org/manual/en/latest/scene_layout/scene/properties.html)
- [B3] Blender, API Python, [Mesh](https://docs.blender.org/api/current/bpy.types.Mesh.html)
- [E1] Epic, [import de Static Meshes](https://dev.epicgames.com/documentation/unreal-engine/importing-static-meshes-in-unreal-engine) : 1 unité = 1 cm
- [E2] Epic, [système de coordonnées](https://dev.epicgames.com/documentation/en-us/unreal-engine/coordinate-system-and-spaces-in-unreal-engine) : main gauche, Z vers le haut
- [E3] Epic, [pipeline FBX Static Mesh](https://dev.epicgames.com/documentation/en-us/unreal-engine/fbx-static-mesh-pipeline-in-unreal-engine) : triangulation, UCX, FBX 2020.2
- [E4] Epic, [options d'import FBX](https://dev.epicgames.com/documentation/unreal-engine/fbx-import-options-reference-in-unreal-engine)
- [E5] Epic, [référence Interchange](https://dev.epicgames.com/documentation/unreal-engine/interchange-import-reference-in-unreal-engine)
- [E6] Epic, [import avec Interchange](https://dev.epicgames.com/documentation/en-us/unreal-engine/importing-assets-using-interchange-in-unreal-engine)
- [E7] Epic, [collision simple et complexe](https://dev.epicgames.com/documentation/en-us/unreal-engine/simple-versus-complex-collision-in-unreal-engine)
- [E8] Epic, [notes de version 5.9](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5-9-release-notes?lang=en-US)
- [E9] Epic, API Python : [StaticMesh](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/StaticMesh), [StaticMeshEditorSubsystem](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/StaticMeshEditorSubsystem?application_version=5.3), [ProceduralMeshLibrary](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/ProceduralMeshLibrary?application_version=5.6), [MeshBuildSettings](https://dev.epicgames.com/documentation/en-us/unreal-engine/python-api/class/MeshBuildSettings?application_version=5.2)
