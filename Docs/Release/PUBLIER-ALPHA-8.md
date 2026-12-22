# Publier l'alpha.8 complète

But : un nouveau joueur extrait trois ZIP et joue, sans appliquer de correctif. À faire sur le PC, dans PowerShell, depuis la racine du dépôt. Il faut environ 20 Go libres et [GitHub CLI](https://cli.github.com/) connecté.

## 1. Préparer le dossier du jeu

**Sans nouveau build (alpha.6 + alpha.7).** Dans un dossier vide, extrais les trois ZIP Windows de l'alpha.6, puis `MotorFighterz-Grenoble-MAJ-alpha.7.zip` par-dessus. Les notes `v0.1.0-alpha.8.md` décrivent ce cas.

**Avec un nouveau build.** Prends le dossier Windows empaqueté par Unreal, celui qui contient `MotorFighterz.exe`. Avant de publier, il faut aussi :

- remplacer dans les notes la première section, qui dit que le jeu est identique à l'alpha.7 ;
- remplacer « Tu n'as rien à télécharger » par le lien du ZIP de mise à jour, ou par les trois ZIP s'il n'y en a pas ;
- garder la même configuration de build que l'alpha.7. Son exécutable s'appelle `MotorFighterz.exe`, sans `-Win64-Shipping` : ce n'est donc pas un build Shipping. Passer en Shipping change normalement le dossier des sauvegardes ;
- vérifier que le nombre de ZIP est toujours de trois, sinon corriger les liens.

## 2. Fabriquer les ZIP

```powershell
powershell -ExecutionPolicy Bypass -File .\Tools\Release\Empaqueter-MotorFighterz.ps1 `
  -DossierJeu "D:\MFZ-source\MotorFighterz-Grenoble" `
  -Sortie "D:\MFZ-alpha8" `
  -DonneesGrenoble "D:\Telechargements\Grenoble-Donnees-ODbL-et-credits.zip"
```

Le ZIP des données se trouve dans la release alpha.6. S'il y a un nouveau build, ajoute `-AncienDossier "D:\MFZ-alpha7\MotorFighterz-Grenoble"` pour obtenir aussi un ZIP de mise à jour. Si la carte a changé, il faut refaire le ZIP des données.

Le script ne modifie pas le jeu et n'envoie rien. Il écarte `Saved` (sauvegardes et journaux), les `.pdb` et le pack radio, puis relit chaque ZIP.

## 3. Essayer les ZIP

- [ ] Extraire les trois ZIP avec l'Explorateur Windows dans un dossier vide.
- [ ] Lancer le jeu depuis ce dossier et suivre la [fiche de test](FICHE-DE-TEST.md).
- [ ] Extraire aussi par-dessus une copie d'une ancienne version, et vérifier que la sauvegarde est toujours là.

## 4. Créer le brouillon

`--target` doit désigner le commit qui a servi au build. Pour alpha.6 + alpha.7, c'est `4eff256468823aa97603e6890b69942707591c17`.

```powershell
$fichiers = (Get-ChildItem "D:\MFZ-alpha8" -File).FullName
gh release create v0.1.0-alpha.8 $fichiers --draft --prerelease `
  --target 4eff256468823aa97603e6890b69942707591c17 `
  --title "MotorFighterz Grenoble alpha.8 : version complète" `
  --notes-file Docs/Release/notes/v0.1.0-alpha.8.md
```

- [ ] Relire le brouillon dans le navigateur : accents, trois ZIP, guide, données, `SHA256SUMS-ZIP.txt`.
- [ ] Publier depuis la page du brouillon.
- [ ] Une fois publié, cliquer sur chaque lien des notes.

## 5. Après la publication

Ajouter à l'alpha.7 le lien vers l'alpha.8 :

```powershell
gh release edit v0.1.0-alpha.7 --notes-file Docs/Release/notes/v0.1.0-alpha.7.md
```

Dans `README.md`, remplacer les deux paragraphes « Télécharger le jeu Windows » et « Mise à jour Windows alpha.7 » par :

> **[Télécharger le jeu Windows (ZIP)](https://github.com/Funesterie/MotorFighterz/releases/tag/v0.1.0-alpha.8).** Télécharge les trois ZIP, extrais-les vers le même dossier de destination, puis lance **MotorFighterz.exe** dans **MotorFighterz-Grenoble**. Aucun outil de décompression supplémentaire, Steam ou Unreal Editor n’est nécessaire. Le bouton GitHub **Code → Download ZIP** télécharge seulement le code, pas le jeu.

## Corriger les accents des alpha.1 à alpha.6

Indépendant de l'alpha.8, faisable à tout moment. Les textes de `notes/` sont ceux des releases, seuls les caractères abîmés changent.

```powershell
foreach ($n in 1..6) {
  gh release edit "v0.1.0-alpha.$n" --notes-file "Docs/Release/notes/v0.1.0-alpha.$n.md"
}
```

**Pour que ça ne revienne pas :** les accents abîmés sont de l'UTF-8 relu avec l'ancien codage de la console Windows (page de codes 850), une fois pour la plupart des notes et deux fois pour l'alpha.4. C'est ce qui arrive quand PowerShell récupère la sortie de `gh` puis la renvoie. Modifie toujours le fichier `.md` et envoie-le avec `--notes-file`, sans passer par une variable ni par `|`.
