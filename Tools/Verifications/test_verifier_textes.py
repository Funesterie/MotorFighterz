"""Le controle des textes trouve bien ce qu'il doit trouver, et rien d'autre."""
import pytest
import verifier_textes as v


def messages(name, text):
    return " | ".join(m for _, m in v.check_file(name, text if isinstance(text, bytes) else text.encode("utf-8")))


def test_french_text_is_accepted():
    assert messages("a.md", "Île Verte, « L’Écho du Garage 38 » : à bientôt, cœur, ÂGE, Â l'eau, pâte…\n") == ""


@pytest.mark.parametrize("word", ["é", "à", "É", "Î", "ç", "’", "…", "œ", "«", "·"])
@pytest.mark.parametrize("wrong", ["cp1252", "latin-1"])
def test_garbled_accents_are_found(word, wrong):
    broken = word.encode("utf-8").decode(wrong)
    assert "accent abime" in messages("a.md", f"mot {broken} mot\n")


@pytest.mark.parametrize("name, data, expected", [
    ("a.md", "é".encode("latin-1"), "UTF-8"),
    ("a.md", "perdu \ufffd", "U+FFFD"),
    ("a.md", b"un\r\ndeux\n", "melangees"),
    ("a.py", "<<<<<<< HEAD\n", "conflit"),
    ("a.py", "def f(:\n", "Python"),
    ("a.py", "x = '\\d'\n", "Python"),
    ("a.uproject", '{"a": 1,}', "JSON"),
    ("a.json", '{"a": 1, "a": 2}', "en double"),
    ("a.ini", "[Section\n", "INI"),
    ("a.ini", "[S]\nsans valeur\n", "INI"),
    ("a.cpp", "void f() { g(; }\n", "en trop"),
    ("a.cpp", "void f() {\n", "jamais ferme"),
    ("a.cpp", "#if A\nint x;\n", "#endif"),
    ("a.cpp", "#endif\n", "sans #if"),
    ("a.cpp", 'auto s = "oubli;\n', "non ferme"),
    ("A.h", '#include "B.generated.h"\n', "au lieu de"),
    ("A.h", '#include "A.generated.h"\n#include "C.h"\n', "dernier"),
    ("A.h", "class A {\n\tGENERATED_BODY()\n};\n", "manque"),
])
def test_faults_are_found(name, data, expected):
    assert expected in messages(name, data)


@pytest.mark.parametrize("name, text", [
    ("a.cpp", "// l'accolade { du commentaire\n/* ( */ char c = '{'; int n = 1'000'000; auto s = \"\\\"(\";\n"),
    ("a.cpp", 'auto s = R"json({"a": [1)json"; auto t = TEXT("}");\n'),
    ("a.cpp", "#if A\nvoid f(int a) {\n#else\nvoid f() {\n#endif\n}\n"),
    ("a.cs", 'var p = @"C:\\"; if (x) { }\n'),
    ("A.h", '#include "C.h"\n#include "A.generated.h"\nclass A {\n\tGENERATED_BODY()\n};\n'),
    ("a.ini", "; note\n[/Script/Engine.X]\n+Liste=(A=1)\n\n"),
    ("image.png", b"\x89PNG\x00\xff"),
])
def test_valid_files_are_accepted(name, text):
    assert messages(name, text) == ""
