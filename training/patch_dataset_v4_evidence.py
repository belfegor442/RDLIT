from pathlib import Path
p=Path("D:/NorthAssembly/RDLIT/training/build_dataset_v4.py")
s=p.read_text(encoding="utf-8")
old='''    forms = [
        f"{n} nació en {birth}, pero es originario de {origin}.",
        f"{n} nació en {birth}; su país de origen es {origin}.",
        f"El lugar de nacimiento de {n} es {birth}, aunque procede de {origin}.",
        f"{n} vino al mundo en {birth}, pero proviene de {origin}.",
    ]
    original = forms[i % len(forms)]
    if i % 4 == 0:
        ev = f"{n} es originario de {origin}"
    elif i % 4 == 1:
        ev = f"su país de origen es {origin}"
    elif i % 4 == 2:
        ev = f"{n} procede de {origin}"
    else:
        ev = f"proviene de {origin}"
'''
new='''    forms = [
        f"{n} nació en {birth}, pero {n} es originario de {origin}.",
        f"{n} nació en {birth}; el país de origen de {n} es {origin}.",
        f"El lugar de nacimiento de {n} es {birth}, aunque {n} procede de {origin}.",
        f"{n} vino al mundo en {birth}, pero {n} proviene de {origin}.",
    ]
    original = forms[i % len(forms)]
    if i % 4 == 0:
        ev = f"{n} es originario de {origin}"
    elif i % 4 == 1:
        ev = f"el país de origen de {n} es {origin}"
    elif i % 4 == 2:
        ev = f"{n} procede de {origin}"
    else:
        ev = f"{n} proviene de {origin}"
'''
if old not in s:
    raise SystemExit("CONTRAST_BLOCK_NOT_FOUND")
s=s.replace(old,new,1)
p.write_text(s,encoding="utf-8")
print("CONTRAST_EVIDENCE_PATCHED")