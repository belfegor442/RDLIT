from pathlib import Path
p = Path("D:/NorthAssembly/RDLIT/training/build_v3_challenge.py")
s = p.read_text(encoding="utf-8")
old = '("Tomás nació en Portugal; su origen es Senegal", "Tomás", "Senegal", "Tomás", "El origen de Tomás es Senegal"),'
new = '("Tomás nació en Portugal; su origen es Senegal", "Tomás", "Senegal", "Tomás; su origen es Senegal"),'
if old not in s:
    raise SystemExit("CONTRAST_CASE_PATCH_NOT_FOUND")
p.write_text(s.replace(old, new), encoding="utf-8")
print("CHALLENGE_CONTRAST_EVIDENCE_FIXED", flush=True)