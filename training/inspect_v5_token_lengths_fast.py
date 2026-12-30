import json, statistics
from pathlib import Path
from tokenizers import Tokenizer
ROOT=Path(r"D:\NorthAssembly\RDLIT\training")
tok=Tokenizer.from_file(str(ROOT/"adapters"/"rdlit-qwen3-4b-qlora-v4"/"tokenizer.json"))
def check(path):
    rows=[json.loads(x) for x in path.read_text(encoding="utf-8").splitlines() if x.strip()]
    system=rows[0]["messages"][0]["content"]
    slen=len(tok.encode(system,add_special_tokens=False).ids)
    plen=[]; total=[]
    for r in rows:
        u=r["messages"][1]["content"]
        c=r["messages"][2]["content"]
        p=len(tok.encode(system+"\n"+u,add_special_tokens=True).ids)+8
        q=len(tok.encode(c,add_special_tokens=False).ids)+4
        plen.append(p); total.append(p+q)
    return {"rows":len(rows),"system_tokens":slen,"prompt_p50":statistics.median(plen),
            "prompt_max":max(plen),"total_p50":statistics.median(total),"total_max":max(total),
            "total_over_768":sum(x>768 for x in total)}
for f in ("train-v5.jsonl","validation-v5.jsonl"):
    print(f,json.dumps(check(ROOT/"dataset"/f)),flush=True)