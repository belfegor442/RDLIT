from pathlib import Path
p = Path("D:/NorthAssembly/RDLIT/training/build_v3_challenge.py")
s = p.read_text(encoding="utf-8")
old = 'add(original, [person(name)], [fact(name, "origin_country", country, ev)], [], "birthplace_origin_contrast")'
new = 'add(original, [person(name)], [fact(name, "origin_country", country, original)], [], "birthplace_origin_contrast")'
if old not in s:
    raise SystemExit("PATCH_MARKER_NOT_FOUND")
p.write_text(s.replace(old, new), encoding="utf-8")
print("CONTRAST_EVIDENCE_NOW_LITERAL_FULL_CLAUSE", flush=True)