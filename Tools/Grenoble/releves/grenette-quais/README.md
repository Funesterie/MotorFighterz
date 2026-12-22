# Relevé : Place Grenette → quais

Données téléchargées le 2026-12-22. Échelle 1:1, mètres, altitudes NGF. Fichier produit par `releves_grenoble.py`, à ne pas corriger à la main.

- 60 bâtiments bordent le trajet, avec 144 façades sur ses voies.
- Hauteurs de ces façades : 144 mesurées, 0 estimées, 0 inconnues.
- 2 bâtiments et 45 façades à vérifier avant de modeler.
- Toutes les altitudes du tableau des rues et des façades viennent du LiDAR HD. Celles des tronçons BD TOPO ne sont pas utilisées : elles s'en écartent par endroits de plus d'un mètre, et les mélanger créerait de fausses pentes.
- Les emprises IGN sont annoncées à 3 m près en position. Les longueurs et largeurs viennent de ces emprises.

## Rues

L'accès n'est « ouvert » que si IGN et OSM le disent tous les deux. « Incertain » veut dire : ne pas ouvrir à la moto sans vérification.

Les largeurs entre façades ne valent que là où une coupe touche un bâtiment des deux côtés : « 3/17 » veut dire 3 coupes sur 17.

| Voie | Tronçon | Longueur | Entre façades, min | Entre façades, médiane | Coupes | Chaussée | Altitudes LiDAR | Accès moto |
|---|---|---|---|---|---|---|---|---|
| Place Grenette | 08036811 | 38,48 | 18,99 | 48,60 | 9/9 | 3,00 (est.) | 211,29 à 211,46 | non ouvert selon IGN et OSM |
| Place Grenette | 08036812 | 49,74 | 32,28 | 37,84 | 9/11 | 3,00 (est.) | 211,37 à 211,43 | non ouvert selon IGN et OSM |
| Place Grenette | 08037031 | 68,98 | 11,33 | 19,68 | 13/15 | 4,00 (est.) | 211,15 à 211,40 | non ouvert selon IGN et OSM |
| Rue Montorge | 08033754 | 78,95 | 8,40 | 9,10 | 17/17 | 3,00 (est.) | 211,45 à 211,82 | incertain |
| Rue Montorge | 08033770 | 101,04 | 13,19 | 13,22 | 4/21 | 3,00 (est.) | 211,01 à 211,81 | ouvert selon IGN et OSM |
| Rue Montorge | 08033900 | 14,90 | 7,20 | 7,40 | 3/4 | 3,00 (est.) | 211,81 à 211,86 | incertain |
| Passage du Jardin de Ville | 08033869 | 75,04 | 78,03 | 78,03 | 1/16 | inconnu | 211,50 à 212,22 | non ouvert selon IGN et OSM |
| Passage du Jardin de Ville | 08033914 | 32,51 | 29,41 | 41,37 | 4/8 | inconnu | 211,46 à 212,19 | incertain |
| Passage du Jardin de Ville | 93486435 | 11,14 | inconnu | inconnu | 0/3 | inconnu | 211,50 à 211,77 | non ouvert selon IGN et OSM |
| Jardin de Ville | 08033865 | 75,17 | 44,65 | 44,65 | 1/16 | inconnu | 211,76 à 212,86 | non ouvert selon IGN et OSM |
| Jardin de Ville | 08033871 | 57,25 | inconnu | inconnu | 0/12 | inconnu | 212,86 à 212,95 | non ouvert selon IGN et OSM |
| Rue Hector Berlioz | 08033744 | 87,94 | 30,96 | 32,53 | 3/19 | 3,00 (est.) | 211,56 à 212,08 | incertain |
| Rue Hector Berlioz | 08033789 | 27,89 | 9,20 | 19,46 | 5/7 | 3,00 (est.) | 212,70 à 212,82 | incertain |
| Rue Hector Berlioz | 08033912 | 8,60 | inconnu | inconnu | 0/3 | 3,00 (est.) | 211,80 à 211,86 | incertain |
| Rue Hector Berlioz | 06382923 | 52,01 | 7,64 | 9,62 | 11/11 | 3,00 (est.) | 212,08 à 212,76 | incertain |
| Quai Stéphane Jay | 08033682 | 22,39 | inconnu | inconnu | 0/5 | 7,00 (est.) | 212,14 à 212,30 | ouvert selon IGN et OSM |
| Quai Stéphane Jay | 08033686 | 51,86 | inconnu | inconnu | 0/11 | 7,00 (est.) | 212,56 à 213,39 | ouvert selon IGN et OSM |
| Quai Stéphane Jay | 08033698 | 44,30 | inconnu | inconnu | 0/10 | 7,00 (est.) | 212,96 à 214,40 | ouvert selon IGN et OSM |
| Quai Stéphane Jay | 08033702 | 31,67 | inconnu | inconnu | 0/7 | 7,00 (est.) | 212,30 à 212,96 | ouvert selon IGN et OSM |
| Quai Stéphane Jay | 08033707 | 31,30 | inconnu | inconnu | 0/7 | 7,00 (est.) | 212,05 à 212,14 | ouvert selon IGN et OSM |
| Quai Stéphane Jay | 08033715 | 92,54 | inconnu | inconnu | 0/20 | 7,00 (est.) | 212,29 à 212,56 | ouvert selon IGN et OSM |
| Quai Stéphane Jay | 35229184 | 174,59 | inconnu | inconnu | 0/36 | 7,00 (est.) | 212,05 à 212,29 | ouvert selon IGN et OSM |

## Façades : Place Grenette

| Bâtiment | Longueur | Hauteur | Sol au pied | À vérifier |
|---|---|---|---|---|
| 02530563 | 13,89 | 18,25 | 211,36 |  |
| 90985963 | 5,81 | 2,69 | 211,16 |  |
| 90985963 | 19,60 | 2,72 | 211,18 |  |
| 02530565 | 5,39 | 21,04 | 211,45 |  |
| 02530568 | 14,93 | 26,32 | 211,47 | oui |
| 02530463 | 12,58 | 23,89 | 211,27 |  |
| 90985963 | 3,06 | 3,28 | 211,14 |  |
| 02530568 | 1,51 | 22,44 | 211,49 | oui |
| 02530463 | 3,35 | 23,81 | 211,21 |  |
| 02530463 | 2,75 | 23,71 | 211,23 |  |
| 02530463 | 4,53 | 23,53 | 211,25 |  |
| 90994918 | 12,55 | 2,32 | 211,28 |  |
| 02530462 | 10,21 | 14,28 | 211,25 |  |
| 90994919 | 1,84 | 4,98 | 211,36 |  |
| 90994918 | 13,06 | 2,57 | 211,33 |  |
| 90994919 | 1,89 | 4,98 | 211,32 |  |
| 90994919 | 1,82 | 0,95 | 211,40 | oui |
| 02530393 | 13,65 | 19,27 | 212,58 |  |
| 90994919 | 1,80 | 4,78 | 211,32 |  |
| 90994919 | 1,94 | 1,96 | 211,41 | oui |
| 02530466 | 11,61 | 16,23 | 211,30 |  |
| 90994919 | 1,84 | 4,46 | 211,32 |  |
| 90994919 | 1,80 | 3,96 | 211,37 |  |
| 90994919 | 1,84 | 4,19 | 211,35 |  |
| 02530467 | 10,24 | 23,11 | 211,44 |  |
| 02530393 | 1,12 | 20,55 | 211,66 |  |
| 02530433 | 13,69 | 18,98 | 211,44 |  |
| 02530436 | 10,72 | 16,51 | 211,43 |  |
| 02530449 | 6,33 | 16,43 | 211,45 |  |
| 02530454 | 6,40 | 14,66 | 211,42 |  |
| 02530459 | 6,02 | 18,14 | 211,42 |  |

## Façades : Rue Montorge

| Bâtiment | Longueur | Hauteur | Sol au pied | À vérifier |
|---|---|---|---|---|
| 02529589 | 2,96 | 4,56 | 211,18 |  |
| 02529078 | 21,01 | 14,88 | 211,01 | oui |
| 02529080 | 12,30 | 16,78 | 211,18 |  |
| 02529796 | 12,31 | 16,16 | 211,25 |  |
| 02529844 | 13,30 | 7,48 | 211,38 |  |
| 02529799 | 14,91 | 15,43 | 211,34 |  |
| 02529791 | 28,61 | 16,73 | 211,52 | oui |
| 02530385 | 7,40 | 16,17 | 211,87 |  |
| 02529790 | 11,81 | 16,30 | 211,80 |  |
| 02530385 | 13,82 | 16,17 | 211,83 |  |
| 02530386 | 11,41 | 17,19 | 211,82 |  |
| 94026575 | 8,01 | 18,99 | 211,80 |  |
| 02530573 | 9,20 | 19,11 | 211,76 |  |
| 02530387 | 15,90 | 16,34 | 211,79 |  |
| 02530569 | 13,20 | 19,08 | 211,71 |  |
| 02530388 | 12,90 | 19,46 | 211,72 |  |
| 02530571 | 12,40 | 19,21 | 211,67 |  |
| 02530389 | 2,00 | 21,19 | 211,70 |  |
| 02530389 | 3,40 | 21,19 | 211,71 |  |
| 02530389 | 1,61 | 21,22 | 211,67 |  |
| 02530389 | 12,70 | 19,68 | 211,59 |  |
| 02530568 | 22,30 | 26,20 | 211,58 |  |
| 02530568 | 1,17 | 20,30 | 211,52 |  |
| 02530390 | 2,70 | 19,59 | 211,56 |  |
| 02530392 | 1,30 | 19,45 | 211,58 |  |
| 02530392 | 4,61 | 19,67 | 211,56 |  |
| 02530391 | 9,79 | 19,62 | 211,55 |  |
| 90994919 | 1,80 | 1,96 | 211,31 | oui |
| 90994919 | 1,86 | 0,69 | 211,33 | oui |
| 90994919 | 1,82 | 0,37 | 211,37 | oui |
| 02530393 | 5,41 | 19,61 | 212,53 |  |
| 02530395 | 18,64 | 16,62 | 211,52 |  |

## Façades : Passage du Jardin de Ville

| Bâtiment | Longueur | Hauteur | Sol au pied | À vérifier |
|---|---|---|---|---|
| 02530282 Hôtel de Lesdiguières | 25,95 | 17,03 | 212,55 |  |
| 02530388 | 12,61 | 17,21 | 211,93 |  |
| 02530406 | 8,79 | 18,54 | 211,70 | oui |
| 02530405 | 37,64 | 8,28 | 211,93 | oui |
| 02530405 | 10,12 | 4,29 | 212,13 |  |
| 02530389 | 17,67 | 16,46 | 211,96 |  |
| 02530390 | 2,12 | 16,34 | 212,01 |  |
| 02530391 | 1,63 | 16,12 | 212,06 |  |
| 02530405 | 17,54 | 5,19 | 212,31 | oui |
| 02530391 | 9,62 | 16,11 | 212,23 |  |
| 02530395 | 3,39 | 12,13 | 212,57 |  |
| 02530393 | 18,88 | 15,18 | 212,38 | oui |

## Façades : Jardin de Ville

| Bâtiment | Longueur | Hauteur | Sol au pied | À vérifier |
|---|---|---|---|---|
| 02707237 Consulat d'Algérie | 15,56 | 6,64 | 214,24 |  |
| 02529058 | 2,18 | 0,43 | 213,73 | oui |
| 02529058 | 2,28 | 0,34 | 213,85 | oui |
| 02529058 | 7,54 | 2,24 | 214,02 | oui |
| 02529058 | 6,53 | 0,26 | 213,91 | oui |
| 02707236 | 33,37 | 4,37 | 214,45 |  |
| 02529844 | 11,75 | 11,22 | 213,94 |  |
| 02529844 | 45,80 | 13,67 | 213,80 |  |
| 02530385 | 9,28 | 16,00 | 211,88 |  |

## Façades : Rue Hector Berlioz

| Bâtiment | Longueur | Hauteur | Sol au pied | À vérifier |
|---|---|---|---|---|
| 02529058 | 9,12 | 0,55 | 213,76 | oui |
| 02529058 | 4,95 | 0,19 | 213,97 | oui |
| 02529058 | 1,43 | 0,27 | 213,88 | oui |
| 02529058 | 2,16 | 0,25 | 213,91 | oui |
| 02529058 | 6,02 | 0,44 | 213,73 | oui |
| 02529058 | 2,50 | 1,62 | 213,91 | oui |
| 02529058 | 2,28 | 0,47 | 213,71 | oui |
| 02530167 | 7,20 | 11,26 | 211,90 |  |
| 02530219 | 19,15 | 13,47 | 211,67 |  |
| 02530220 | 28,56 | 22,01 | 211,75 |  |
| 02530221 | 36,11 | 20,18 | 212,07 |  |
| 02530282 Hôtel de Lesdiguières | 5,91 | 14,79 | 212,48 |  |
| 02530223 TMG - Grand Théâtre | 6,93 | 22,41 | 212,30 |  |
| 02530282 Hôtel de Lesdiguières | 1,50 | 5,95 | 212,22 | oui |
| 02530282 Hôtel de Lesdiguières | 1,14 | 5,94 | 212,24 | oui |
| 02530282 Hôtel de Lesdiguières | 1,10 | 5,93 | 212,25 | oui |
| 02530223 TMG - Grand Théâtre | 2,97 | 23,42 | 212,35 |  |
| 02530223 TMG - Grand Théâtre | 1,08 | 22,69 | 212,37 |  |
| 02530282 Hôtel de Lesdiguières | 25,42 | 15,94 | 212,51 |  |
| 02530223 TMG - Grand Théâtre | 10,69 | 21,94 | 212,46 |  |
| 02530282 Hôtel de Lesdiguières | 18,99 | 7,99 | 212,39 | oui |
| 02530282 Hôtel de Lesdiguières | 1,00 | 18,03 | 212,51 | oui |
| 02530225 TMG - Grand Théâtre | 13,74 | 18,69 | 212,59 |  |
| 02530223 TMG - Grand Théâtre | 8,29 | 20,23 | 212,73 |  |
| 02530282 Hôtel de Lesdiguières | 19,88 | 16,65 | 212,60 |  |
| 02530284 | 2,12 | 16,44 | 212,79 |  |
| 02530223 TMG - Grand Théâtre | 8,68 | 19,58 | 212,79 |  |
| 02530282 Hôtel de Lesdiguières | 4,53 | 16,36 | 212,79 |  |
| 02531195 Collégiale Saint-André | 5,54 | 13,15 | 212,91 | oui |
| 02530223 TMG - Grand Théâtre | 2,62 | 13,47 | 212,80 | oui |
| 02531195 Collégiale Saint-André | 2,25 | 13,62 | 213,04 |  |
| 02531195 Collégiale Saint-André | 1,00 | 13,28 | 213,03 | oui |
| 02531195 Collégiale Saint-André | 1,06 | 10,56 | 213,03 | oui |
| 02531195 Collégiale Saint-André | 5,85 | 13,12 | 213,08 | oui |
| 02531195 Collégiale Saint-André | 1,36 | 11,22 | 213,11 | oui |
| 02531195 Collégiale Saint-André | 1,58 | 11,62 | 213,19 | oui |

## Façades : Quai Stéphane Jay

| Bâtiment | Longueur | Hauteur | Sol au pied | À vérifier |
|---|---|---|---|---|
| 02528923 | 36,29 | 19,35 | 213,39 |  |
| 02529066 | 12,81 | 18,41 | 212,76 |  |
| 02529065 | 14,70 | 14,43 | 212,51 |  |
| 02529056 Ancien Hôtel de Viennois | 4,14 | 8,42 | 212,15 | oui |
| 02529057 Ancien Hôtel de Viennois | 1,75 | 12,66 | 212,14 |  |
| 02529056 Ancien Hôtel de Viennois | 3,61 | 0,05 | 212,10 | oui |
| 02529056 Ancien Hôtel de Viennois | 26,95 | 11,44 | 212,07 |  |
| 02529056 Ancien Hôtel de Viennois | 8,58 | 8,44 | 213,19 | oui |
| 02530167 | 7,07 | 11,16 | 212,00 |  |
| 02530167 | 7,18 | 11,26 | 211,90 |  |
| 02530219 | 11,62 | 13,25 | 211,98 |  |
| 02530219 | 16,11 | 12,21 | 211,95 |  |
| 02530220 | 26,14 | 20,95 | 211,92 |  |
| 02530221 | 37,84 | 19,01 | 211,97 |  |
| 02530223 TMG - Grand Théâtre | 49,77 | 21,72 | 212,02 |  |
| 02530223 TMG - Grand Théâtre | 1,52 | 14,26 | 212,13 | oui |
| 36575950 Palais du Parlement du Dauphiné | 13,95 | 13,24 | 212,10 | oui |
| 02530829 Palais du Parlement du Dauphiné | 10,88 | 12,60 | 212,14 |  |
| 02530829 Palais du Parlement du Dauphiné | 31,54 | 12,89 | 212,22 | oui |
| 02530829 Palais du Parlement du Dauphiné | 23,55 | 12,54 | 212,20 | oui |
| 02530829 Palais du Parlement du Dauphiné | 5,23 | 12,39 | 212,39 | oui |
| 02530216 | 10,79 | 18,98 | 212,65 |  |
| 02530215 | 3,92 | 6,79 | 212,47 | oui |
| 02530216 | 21,12 | 17,80 | 212,93 |  |

## Bâtiments à vérifier

- 02529058 : le LiDAR ne voit presque pas de volume ici : demoli, construit apres le vol ou souterrain
- 36575950 : hauteur BD TOPO 12.4 m hors de la plage LiDAR 17.88 a 20.24 m (+/- 3 m)

Sources : IGN BD TOPO V3 et LiDAR HD (Licence Ouverte 2.0) ; © contributeurs OpenStreetMap (ODbL 1.0).
