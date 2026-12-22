#!/usr/bin/env python3
"""Syntaxe et encodage des fichiers texte du depot, sans Unreal ni dependance.

Controle tous les fichiers suivis par git :
  - texte : UTF-8 valide, pas d'accents abimes (un "e accent aigu" devenu deux signes), pas de caractere nul ni de
    marque de conflit git, une seule sorte de fin de ligne par fichier ;
  - Python : le fichier se compile, sans avertissement de syntaxe ;
  - JSON et .uproject : JSON valide, sans cle en double ;
  - .ini : chaque ligne est une section, un commentaire ou une affectation ;
  - C++ et C# : parentheses, accolades, crochets, chaines et #if / #endif bien fermes ; l'en-tete .generated.h porte
    le nom du fichier et vient apres tous les autres #include. Ce n'est pas une compilation.

Usage : python Tools/Verifications/verifier_textes.py [dossier du depot]
Renvoie 1 si un probleme est trouve.
"""
import json
import re
import subprocess
import sys
import warnings
from pathlib import Path

TEXT = {".cpp", ".h", ".inl", ".cs", ".py", ".ini", ".md", ".txt", ".json", ".uproject", ".uplugin", ".yml", ".yaml",
        ".gitignore", ".gitattributes"}
CODE = {".cpp", ".h", ".inl", ".cs"}
JSON = {".json", ".uproject", ".uplugin"}

# Debut d'une lettre accentuee UTF-8 relue en Windows-1252 : A tilde, A circonflexe, A rond ou a circonflexe, puis un signe
# que le francais ne met jamais derriere. Ecrit en \u pour que ce fichier passe son propre controle.
_CP1252 = "\u20ac\u201a\u0192\u201e\u2026\u2020\u2021\u02c6\u2030\u0160\u2039\u0152\u017d\u2018\u2019\u201c\u201d\u2022" \
          "\u2013\u2014\u02dc\u2122\u0161\u203a\u0153\u017e\u0178"
MOJIBAKE = re.compile("[\u00c2\u00c3\u00c5][\u0080-\u00bf" + _CP1252 + "]|\u00e2[\u0080-\u009f\u20ac\u201a\u2020\u2021]")
CONFLICT = re.compile(r"^(<{7} |>{7} |\|{7} )", re.M)
PAIRS = {")": "(", "]": "[", "}": "{"}


def line_of(text, pos):
    return text.count("\n", 0, pos) + 1


def check_text(data):
    """(texte ou None, problemes) d'un fichier lu en octets. Un probleme : (ligne, message)."""
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError as error:
        return None, [(data.count(b"\n", 0, error.start) + 1, "n'est pas en UTF-8")]
    out = []
    if "\0" in text:
        out.append((line_of(text, text.index("\0")), "caractere nul"))
    if "\ufffd" in text:
        out.append((line_of(text, text.index("\ufffd")), "caractere de remplacement U+FFFD : un accent a ete perdu"))
    for m in MOJIBAKE.finditer(text):
        out.append((line_of(text, m.start()), f"accent abime : {m.group()!r}"))
    m = CONFLICT.search(text)
    if m:
        out.append((line_of(text, m.start()), "marque de conflit git"))
    crlf = data.count(b"\r\n")
    if crlf and crlf != data.count(b"\n"):
        out.append((1, "fins de ligne Windows et Unix melangees"))
    return text, out


def check_python(text, name):
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        try:
            compile(text, name, "exec", dont_inherit=True)
        except (SyntaxError, Warning) as error:
            return [(getattr(error, "lineno", None) or 1, f"Python : {error}")]
    return []


def check_json(text):
    def unique(pairs):
        keys = [k for k, _ in pairs]
        twice = sorted({k for k in keys if keys.count(k) > 1})
        if twice:
            raise ValueError("cle en double : " + ", ".join(twice))
        return dict(pairs)

    try:
        json.loads(text, object_pairs_hook=unique)
    except ValueError as error:
        return [(getattr(error, "lineno", 1), f"JSON : {error}")]
    return []


def check_ini(text):
    out = []
    for n, line in enumerate(text.splitlines(), 1):
        line = line.strip()
        if not line or line[0] in ";#" or (line[0] == "[" and line[-1] == "]") or (line[0] != "[" and "=" in line):
            continue
        out.append((n, f"INI : ligne incomprise : {line[:60]}"))
    return out


# Commentaires, chaines (brutes C++, verbatim C#, ordinaires) et caracteres ; l'apostrophe de 1'000 n'ouvre rien.
_TOKEN = re.compile(r"""
    (?P<skip>//[^\n]*|/\*.*?\*/
      |(?:\b(?:u8|[uUL])?R"(?P<tag>[^()\\\s]{0,16})\(.*?\)(?P=tag)")
      |@"(?:[^"]|"")*"
      |"(?:[^"\\\n]|\\.)*"
      |(?<![0-9a-fA-F])'(?:[^'\\\n]|\\.)+')
    |(?P<open_comment>/\*)|(?P<quote>")
    |(?P<directive>^[ \t]*\#[ \t]*(?:if|ifdef|ifndef|elif|else|endif)\b)
    |(?P<bracket>[()\[\]{}])""", re.S | re.M | re.X)


def check_code(text):
    out, stack, conds = [], [], []
    for m in _TOKEN.finditer(text):
        n = line_of(text, m.start())
        if m["skip"]:
            continue
        if m["open_comment"] or m["quote"]:
            return out + [(n, "commentaire ou chaine non ferme")]
        if m["directive"]:
            word = m["directive"].replace("#", " ").split()[0]
            if word.startswith("if"):
                conds.append((n, list(stack)))
            elif not conds:
                return out + [(n, f"#{word} sans #if")]
            elif word == "endif":
                conds.pop()
            else:       # l'autre branche repart de l'etat d'avant le #if
                stack = list(conds[-1][1])
            continue
        c = m["bracket"]
        if c in "([{":
            stack.append((c, n))
        elif not stack or stack[-1][0] != PAIRS[c]:
            return out + [(n, f"'{c}' en trop" + (f" ('{stack[-1][0]}' ouvert ligne {stack[-1][1]})" if stack else ""))]
        else:
            stack.pop()
    out += [(n, "#if sans #endif") for n, _ in conds]
    out += [(n, f"'{c}' jamais ferme") for c, n in stack]
    return out


def check_generated(text, stem):
    includes = [(line_of(text, m.start()), m[1]) for m in re.finditer(r'^[ \t]*#[ \t]*include[ \t]+["<]([^">]+)[">]', text, re.M)]
    generated = [i for i, (_, name) in enumerate(includes) if name.endswith(".generated.h")]
    out = []
    for i in generated:
        n, name = includes[i]
        if name != stem + ".generated.h":
            out.append((n, f"{name} au lieu de {stem}.generated.h"))
        if i != len(includes) - 1:
            out.append((n, f"{name} doit etre le dernier #include"))
    if not generated and re.search(r"^[ \t]*GENERATED_(?:U?CLASS_|USTRUCT_)?BODY\(", text, re.M):
        out.append((1, f"#include \"{stem}.generated.h\" manque"))
    return out


def check_file(path, data):
    """Problemes d'un fichier : [(ligne, message)]."""
    path = Path(path)
    suffix = path.suffix.lower() or path.name
    if suffix not in TEXT:
        return []
    text, out = check_text(data)
    if text is None:
        return out
    if suffix == ".py":
        out += check_python(text, str(path))
    elif suffix in JSON:
        out += check_json(text)
    elif suffix == ".ini":
        out += check_ini(text)
    elif suffix in CODE:
        out += check_code(text)
        if suffix == ".h":
            out += check_generated(text, path.stem)
    return out


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parents[2])
    names = subprocess.run(["git", "-C", str(root), "ls-files", "-z"], check=True, capture_output=True).stdout
    files = [f for f in names.decode("utf-8").split("\0") if f and (root / f).is_file()]
    problems = 0
    for name in files:
        for line, message in check_file(name, (root / name).read_bytes()):
            problems += 1
            print(f"{name}:{line}: {message}")
    print(f"{len(files)} fichiers controles, {problems} probleme(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
