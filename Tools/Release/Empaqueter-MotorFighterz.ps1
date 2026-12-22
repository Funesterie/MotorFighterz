<#
.SYNOPSIS
Fabrique les ZIP d'une version complète de MotorFighterz, prêts pour une release GitHub.

.DESCRIPTION
Le dossier du jeu n'est jamais modifié. Le script :
  - vérifie que les fichiers indispensables sont là ;
  - écarte les sauvegardes, journaux, symboles de débogage et le pack radio ;
  - prend les crédits et guides à jour dans le dépôt ;
  - répartit le tout en ZIP de moins de 2 Gio (limite de GitHub par fichier) ;
  - relit chaque ZIP et compare chaque fichier à l'original ;
  - écrit SHA256SUMS-ZIP.txt.
Compatible avec le PowerShell 5.1 fourni avec Windows. Rien n'est envoyé sur Internet.

.PARAMETER DossierJeu
Dossier qui contient directement MotorFighterz.exe et les dossiers Engine et MotorFighterz.

.PARAMETER Sortie
Dossier où écrire les ZIP. Il doit être vide ou ne pas exister.

.PARAMETER AncienDossier
Facultatif : jeu complet de la version précédente. Produit en plus un ZIP de mise à jour
avec les seuls fichiers nouveaux ou modifiés.

.PARAMETER DonneesGrenoble
Facultatif : Grenoble-Donnees-ODbL-et-credits.zip, copié tel quel et ajouté aux sommes SHA-256.

.EXAMPLE
powershell -ExecutionPolicy Bypass -File .\Empaqueter-MotorFighterz.ps1 -DossierJeu D:\MFZ\MotorFighterz-Grenoble -Sortie D:\MFZ-alpha8
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$DossierJeu,
    [Parameter(Mandatory = $true)][string]$Sortie,
    [string]$AncienDossier,
    [string]$DonneesGrenoble,
    [ValidatePattern('^alpha\.\d+$')][string]$Version = 'alpha.8',
    [ValidateRange(1, 2147000000)][long]$TailleMax = 1900000000
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$Racine = 'MotorFighterz-Grenoble'
$Depot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$Exclus = @(
    '^(MotorFighterz|Engine)/Saved/',
    '^MotorFighterz/Content/NossenData/Radio/',
    '^Manifest_[^/]*\.txt$',
    '\.(pdb|log|dmp|sav)$'
)
$Requis = @(
    'MotorFighterz.exe',
    'NOTICES.txt',
    'Engine/Extras/Redist/en-us/vc_redist.x64.exe',
    'MotorFighterz/Content/Paks/global.ucas',
    'MotorFighterz/Content/Paks/global.utoc',
    'MotorFighterz/Content/Paks/MotorFighterz-Windows.pak',
    'MotorFighterz/Content/Paks/MotorFighterz-Windows.ucas',
    'MotorFighterz/Content/Paks/MotorFighterz-Windows.utoc'
)
# Nom dans le jeu -> fichier du dépôt.
$Documents = @{
    'CREDITS.md'           = 'CREDITS.md'
    'GUIDE DES TOUCHES.md' = 'GUIDE-DES-TOUCHES.md'
    'RADIO-PERSONNELLE.md' = 'RADIO-PERSONNELLE.md'
}

function Format-Taille([long]$Octets) { '{0:N0} Mo' -f ($Octets / 1000000) }

function Get-CheminAbsolu([string]$Chemin) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Chemin)
}

function Get-FichiersJeu([string]$Dossier) {
    $base = (Get-Item -LiteralPath $Dossier).FullName.TrimEnd('\', '/')
    foreach ($f in Get-ChildItem -LiteralPath $base -Recurse -File -Force) {
        [pscustomobject]@{
            Nom    = $f.FullName.Substring($base.Length + 1).Replace('\', '/')
            Source = $f.FullName
            Taille = $f.Length
            Sha    = $null
        }
    }
}

function Test-Exclu([string]$Nom) {
    foreach ($motif in $Exclus) { if ($Nom -match $motif) { return $true } }
    return $false
}

# Copie un flux et renvoie le SHA-256 de ce qui a été lu.
function Copy-FluxAvecSha($Entree, $Destination) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $tampon = New-Object byte[] 4194304
        while (($lu = $Entree.Read($tampon, 0, $tampon.Length)) -gt 0) {
            [void]$sha.TransformBlock($tampon, 0, $lu, $null, 0)
            if ($null -ne $Destination) { $Destination.Write($tampon, 0, $lu) }
        }
        [void]$sha.TransformFinalBlock($tampon, 0, 0)
        return [BitConverter]::ToString($sha.Hash).Replace('-', '').ToLowerInvariant()
    }
    finally { $sha.Dispose() }
}

function Get-Sha([string]$Chemin) {
    $flux = [System.IO.File]::OpenRead($Chemin)
    try { return Copy-FluxAvecSha $flux $null } finally { $flux.Dispose() }
}

function Write-Zip([string]$Chemin, $Fichiers) {
    Write-Host "Écriture de $(Split-Path -Leaf $Chemin) ($(@($Fichiers).Count) fichiers)"
    $zip = [System.IO.Compression.ZipFile]::Open($Chemin, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($f in $Fichiers) {
            # Les conteneurs Unreal sont déjà compressés.
            $niveau = [System.IO.Compression.CompressionLevel]::Optimal
            if ($f.Nom -match '\.(ucas|pak)$') { $niveau = [System.IO.Compression.CompressionLevel]::NoCompression }
            $entree = $zip.CreateEntry("$Racine/$($f.Nom)", $niveau)
            $date = [System.IO.File]::GetLastWriteTime($f.Source)
            if ($date.Year -ge 1980 -and $date.Year -le 2107) { $entree.LastWriteTime = [DateTimeOffset]$date }
            $lecture = [System.IO.File]::OpenRead($f.Source)
            try {
                $ecriture = $entree.Open()
                try { $f.Sha = Copy-FluxAvecSha $lecture $ecriture } finally { $ecriture.Dispose() }
            }
            finally { $lecture.Dispose() }
        }
    }
    finally { $zip.Dispose() }
    if ((Get-Item -LiteralPath $Chemin).Length -ge 2147483648) {
        throw "$Chemin atteint 2 Gio, GitHub le refusera. Relance avec un -TailleMax plus petit."
    }
}

function Test-Zip([string]$Chemin, $Fichiers) {
    Write-Host "Vérification de $(Split-Path -Leaf $Chemin)"
    $attendus = @{}
    foreach ($f in $Fichiers) { $attendus["$Racine/$($f.Nom)"] = $f.Sha }
    $zip = [System.IO.Compression.ZipFile]::OpenRead($Chemin)
    try {
        if ($zip.Entries.Count -ne $attendus.Count) { throw "$Chemin : nombre de fichiers inattendu." }
        foreach ($entree in $zip.Entries) {
            $flux = $entree.Open()
            try { $sha = Copy-FluxAvecSha $flux $null } finally { $flux.Dispose() }
            if ($attendus[$entree.FullName] -ne $sha) { throw "$Chemin : $($entree.FullName) est différent de l'original." }
        }
    }
    finally { $zip.Dispose() }
}

# --- Contrôles, avant d'écrire quoi que ce soit ---

$DossierJeu = Get-CheminAbsolu $DossierJeu
$Sortie = Get-CheminAbsolu $Sortie
if (-not (Test-Path -LiteralPath (Join-Path $DossierJeu 'MotorFighterz.exe') -PathType Leaf)) {
    throw "MotorFighterz.exe est introuvable dans $DossierJeu. Donne le dossier qui le contient directement."
}
$separateur = [System.IO.Path]::DirectorySeparatorChar
if (($Sortie.TrimEnd('\', '/') + $separateur).StartsWith($DossierJeu.TrimEnd('\', '/') + $separateur, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Le dossier de sortie ne doit pas être dans le dossier du jeu.'
}
if ((Test-Path -LiteralPath $Sortie) -and @(Get-ChildItem -LiteralPath $Sortie -Force).Count -gt 0) {
    throw "$Sortie n'est pas vide. Choisis un autre dossier : le script n'écrase rien."
}
if ($DonneesGrenoble) {
    $DonneesGrenoble = Get-CheminAbsolu $DonneesGrenoble
    if (-not (Test-Path -LiteralPath $DonneesGrenoble -PathType Leaf)) { throw "$DonneesGrenoble est introuvable." }
}
if ($AncienDossier) {
    $AncienDossier = Get-CheminAbsolu $AncienDossier
    if (-not (Test-Path -LiteralPath (Join-Path $AncienDossier 'MotorFighterz.exe') -PathType Leaf)) {
        throw "MotorFighterz.exe est introuvable dans l'ancien dossier $AncienDossier."
    }
}

$tous = @(Get-FichiersJeu $DossierJeu)
$ecartes = @($tous | Where-Object { Test-Exclu $_.Nom })
$fichiers = @($tous | Where-Object { -not (Test-Exclu $_.Nom) -and -not $Documents.ContainsKey($_.Nom) })
foreach ($nom in $Documents.Keys) {
    $source = Get-Item -LiteralPath (Join-Path $Depot $Documents[$nom])
    $fichiers += [pscustomobject]@{ Nom = $nom; Source = $source.FullName; Taille = $source.Length; Sha = $null }
}

$noms = @($fichiers | ForEach-Object { $_.Nom })
$manquants = @($Requis | Where-Object { $noms -notcontains $_ })
if ($manquants.Count -gt 0) { throw "Jeu incomplet, il manque : $($manquants -join ', ')" }

$executables = @($noms | Where-Object { $_ -match '^MotorFighterz/Binaries/Win64/MotorFighterz[^/]*\.exe$' })
if ($executables.Count -ne 1) {
    throw "Il faut un seul exécutable du jeu dans MotorFighterz/Binaries/Win64, trouvé : $($executables.Count). $($executables -join ', ')"
}
if ($executables[0] -match 'Shipping') {
    Write-Warning 'Build Shipping : les sauvegardes changent normalement de dossier (%LOCALAPPDATA%). Les versions alpha.1 à alpha.7 n''étaient pas en Shipping. Vérifie la reprise des sauvegardes avant de publier.'
}
$tropGros = @($fichiers | Where-Object { $_.Taille -gt $TailleMax })
if ($tropGros.Count -gt 0) {
    throw "Ces fichiers dépassent la taille maximale d'un ZIP : $(($tropGros | ForEach-Object { $_.Nom }) -join ', ')"
}

Write-Host "MotorFighterz $Version : $($fichiers.Count) fichiers, $(Format-Taille ($fichiers | Measure-Object Taille -Sum).Sum)"
if ($ecartes.Count -gt 0) {
    Write-Host "Non inclus ($($ecartes.Count)) :"
    $ecartes | Select-Object -First 20 | ForEach-Object { Write-Host "  $($_.Nom)" }
    if ($ecartes.Count -gt 20) { Write-Host "  ... et $($ecartes.Count - 20) autres" }
}

# --- Répartition : les plus gros d'abord, dans le premier ZIP où ça tient ---

$lots = New-Object System.Collections.ArrayList
foreach ($f in ($fichiers | Sort-Object @{ Expression = 'Taille'; Descending = $true }, @{ Expression = 'Nom' })) {
    $lot = $lots | Where-Object { $_.Taille + $f.Taille -le $TailleMax } | Select-Object -First 1
    if ($null -eq $lot) {
        $lot = [pscustomobject]@{ Taille = [long]0; Fichiers = (New-Object System.Collections.ArrayList) }
        [void]$lots.Add($lot)
    }
    [void]$lot.Fichiers.Add($f)
    $lot.Taille += $f.Taille
}

# --- Écriture et relecture ---

[void](New-Item -ItemType Directory -Force -Path $Sortie)
for ($i = 0; $i -lt $lots.Count; $i++) {
    $chemin = Join-Path $Sortie ('MotorFighterz-Grenoble-Windows-{0:00}-sur-{1:00}.zip' -f ($i + 1), $lots.Count)
    Write-Zip $chemin $lots[$i].Fichiers
    Test-Zip $chemin $lots[$i].Fichiers
}

if ($AncienDossier) {
    $anciens = @{}
    foreach ($a in Get-FichiersJeu $AncienDossier) { if (-not (Test-Exclu $a.Nom)) { $anciens[$a.Nom] = $a } }
    $changes = @($fichiers | Where-Object {
            -not $anciens.ContainsKey($_.Nom) -or
            $anciens[$_.Nom].Taille -ne $_.Taille -or
            (Get-Sha $anciens[$_.Nom].Source) -ne $_.Sha
        })
    $supprimes = @($anciens.Keys | Where-Object { $noms -notcontains $_ } | Sort-Object)
    if ($supprimes.Count -gt 0) {
        Write-Warning "Fichiers de l'ancienne version absents de la nouvelle, qu'un ZIP de mise à jour ne supprime pas : $($supprimes -join ', ')"
    }
    $tailleMaj = [long]0
    foreach ($c in $changes) { $tailleMaj += $c.Taille }
    if ($changes.Count -eq 0) {
        Write-Host 'Mise à jour : aucun fichier différent, pas de ZIP de mise à jour.'
    }
    elseif ($tailleMaj -gt $TailleMax) {
        Write-Warning "Mise à jour trop grosse pour un seul ZIP ($(Format-Taille $tailleMaj)) : demande aux joueurs de reprendre les ZIP complets."
    }
    else {
        $chemin = Join-Path $Sortie "MotorFighterz-Grenoble-MAJ-$Version.zip"
        Write-Zip $chemin $changes
        Test-Zip $chemin $changes
    }
}

Copy-Item -LiteralPath (Join-Path $Depot 'GUIDE-DES-TOUCHES.md') -Destination $Sortie
if ($DonneesGrenoble) {
    Copy-Item -LiteralPath $DonneesGrenoble -Destination (Join-Path $Sortie 'Grenoble-Donnees-ODbL-et-credits.zip')
}

$publies = @(Get-ChildItem -LiteralPath $Sortie -File | Sort-Object Name)
$lignes = foreach ($p in $publies) { "$(Get-Sha $p.FullName)  $($p.Name)" }
[System.IO.File]::WriteAllText((Join-Path $Sortie 'SHA256SUMS-ZIP.txt'), (($lignes -join "`n") + "`n"), (New-Object System.Text.UTF8Encoding $false))

Write-Host "`nTerminé, tous les ZIP ont été relus et correspondent aux originaux :"
foreach ($p in $publies) { Write-Host ('  {0,10}  {1}' -f (Format-Taille $p.Length), $p.Name) }
if (-not $DonneesGrenoble) { Write-Warning 'Grenoble-Donnees-ODbL-et-credits.zip n''a pas été fourni : pense à le joindre à la release.' }
