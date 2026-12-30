from pathlib import Path
p = Path("D:/NorthAssembly/RDLIT/training/generate_hard_cases_v3.py")
s = p.read_text(encoding="utf-8")
marker = "extra = []"
addition = '''names.extend(["Ágata","Anouk","Bastian","Berta","Cayetano","Dunia","Edurne","Fiona","Gonzalo","Irati","Joaquín","Kenza","Lourdes","Mauro","Néstor","Omar","Sira","Tadeo","Úrsula","Víctor","Walter","Ximena","Yago","Zaira","Amina"])
extra = []'''
if marker not in s:
    raise SystemExit("PATCH_MARKER_MISSING")
s = s.replace(marker, addition, 1)
p.write_text(s, encoding="utf-8")
print("ADDED_EXTRA_NAMES", flush=True)