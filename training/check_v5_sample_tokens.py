import json
from pathlib import Path
from tokenizers import Tokenizer
root=Path(r"D:\NorthAssembly\RDLIT\training")
tok=Tokenizer.from_file(str(root/"adapters"/"rdlit-qwen3-4b-qlora-v4"/"tokenizer.json"))
rows=[json.loads(x) for x in (root/"dataset"/"train-v5.jsonl").read_text(encoding="utf-8").splitlines()[:5]]
system=rows[0]["messages"][0]["content"]
print("system_tokens",len(tok.encode(system).ids),flush=True)
for i,r in enumerate(rows):
 u=r["messages"][1]["content"]; c=r["messages"][2]["content"]
 print(i,"user_tokens",len(tok.encode(u).ids),"completion_tokens",len(tok.encode(c).ids),
       "combined_rough",len(tok.encode(system).ids)+len(tok.encode(u).ids)+len(tok.encode(c).ids)+32,flush=True)