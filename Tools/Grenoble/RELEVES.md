# Relevés de Grenoble à l'échelle 1:1

`releves_grenoble.py` prépare des fiches de mesures pour modeler un secteur : emprises, façades, hauteurs, niveaux du sol et largeurs de rue, en mètres. Il ne touche ni au fichier Blender ni aux données du jeu.

```
pip install -r requirements.txt
python releves_grenoble.py grenette-quais                # télécharge, puis écrit releves/grenette-quais/
python releves_grenoble.py grenette-quais --hors-ligne   # rejoue le cache
python -m unittest discover -s tests -v                  # tests, sans réseau
```

Pour un autre quartier, ajoute une entrée dans `secteurs.json` : une emprise en longitude et latitude (2,5 km de côté au plus) et les noms des voies. Un nom absent de la BD TOPO arrête le script au lieu d'être ignoré. Pour rafraîchir les données, supprime `cache/releves/<secteur>`.

## Fichiers produits

| Fichier | Contenu |
|---|---|
| `README.md` | Fiche à lire : rues, façades, points à vérifier |
| `plan.svg` | Plan de contrôle, façades à vérifier en rouge |
| `batiments.csv`, `facades.csv`, `coupes_rues.csv` | Tableaux (séparateur `;`) |
| `releve.json` | Tout, avec les contours, la source, la méthode et la précision de chaque valeur |

Les coordonnées locales ont la même origine que `build_grenoble.py` (place Victor-Hugo), avec x vers l'est et y vers le nord. Les altitudes sont en NGF, sans décalage : le `Z0` du jeu vient d'un autre relief (Copernicus) et ne doit pas leur être soustrait tel quel.

## Ce que valent les valeurs

- **Longueurs et largeurs** : tirées des emprises de la BD TOPO, d'origine cadastrale. L'IGN annonce 3 m de précision en position pour la plupart. Une longueur au centimètre dans le tableau n'est donc pas exacte au centimètre.
- **Hauteur de façade** : bord du toit moins pied de la façade, lus dans le LiDAR HD (maille de 0,5 m). Un arbre ou une emprise décalée peut la fausser. La façade est marquée « à vérifier » si le bord du toit est irrégulier (plus de 3 m d'écart interquartile), si elle fait moins de 2 m ou moins de la moitié de la hauteur médiane du bâtiment.
- **Mesuré ou estimé** : une hauteur BD TOPO obtenue par interpolation est « estimée ». Les étages, la chaussée et les étiquettes OSM le sont aussi, car ce sont des déclarations.
- **Altitudes** : LiDAR HD. La BD TOPO ne sert de secours que pour le sol d'un bâtiment sans LiDAR, et le bâtiment est alors signalé. Ne mélange pas les deux dans un même profil.
- **Entre façades** : distance entre emprises, perpendiculairement à l'axe, tous les 5 m. Un kiosque compte comme un bâtiment. Sans bâtiment des deux côtés, la largeur reste « inconnu ». Ce n'est pas la largeur de la chaussée.
- **Voie d'une façade** : l'axe BD TOPO le plus proche, visible depuis la façade. À un angle de place, ce n'est pas toujours le nom attendu : la façade de 18,64 m à l'angle de la Grande Rue, côté place Grenette, est rangée sous « Rue Montorge ».
- **Accès moto** : « ouvert » seulement si l'IGN et OSM le disent tous les deux. Un désaccord ou une source muette donne « incertain ». Cela ne remplace pas la signalisation sur place.

Les seuils sont en tête du script. Ce sont des choix de départ, pas des normes.

OpenStreetMap est demandé à Overpass, puis à l'API principale si Overpass est saturé. Cette dernière est prévue pour l'édition : garde des secteurs petits et laisse le cache travailler.
