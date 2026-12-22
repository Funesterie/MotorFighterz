# Vérifications automatiques

GitHub les lance sur chaque pull request et à chaque changement de `main`. Elles n’ont besoin ni d’Unreal, ni des assets, ni des données de carte. Pour les lancer sur le PC, depuis la racine du dépôt :

```
python Tools/Verifications/verifier_textes.py
python -m pip install -r Tools/Grenoble/tests/requirements.txt
python -m pytest
```

- `verifier_textes.py` contrôle les fichiers suivis par git : UTF-8, accents abîmés, fins de ligne mélangées, marques de conflit, syntaxe Python, JSON et `.ini`, et accolades, chaînes et `#if` du C++. Ce n’est pas une compilation : une erreur de type ou un nom inconnu passe.
- `Tools/Grenoble/tests` fait tourner les générateurs sur une petite ville inventée : échelle 1:1, largeur des rues, fichiers lisibles par le jeu, voies à droite, parcours des courses, lieux, tram et bus. La vraie ville n’est pas reconstruite, donc ces tests ne disent rien de ses données.
- Le plugin `MFControleImport` est aussi testé quand il est présent, avec un faux module `unreal`. Les tests de `Tools/ControleEchelle` demandent Blender : ils ne sont pas lancés ici.
