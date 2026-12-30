import json, time, warnings
from pathlib import Path
import torch
from unsloth import FastLanguageModel
warnings.filterwarnings("ignore")
ROOT=Path("D:/NorthAssembly/RDLIT/training")
SYS=ROOT/"evaluation"/"training-system-prompt.txt"
DATA=ROOT/"evaluation"/"v3_challenge.jsonl"
V3=ROOT/"adapters"/"rdlit-qwen3-4b-qlora-v3"
V2=ROOT/"adapters"/"rdlit-qwen3-4b-qlora-v2"
OUT=ROOT/"evaluation"/"v3-v2-challenge-training-prompt.jsonl"
SUMMARY=ROOT/"evaluation"/"v3-v2-challenge-training-prompt-summary.json"
RULE=(" Regla crítica de atribución: 'nació en X' solo declara lugar de nacimiento y NUNCA demuestra "
      "origin_country. Solo extrae origin_country cuando una cláusula independiente diga explícitamente "
      "que esa misma persona es de, procede de, proviene de o es originaria de un país.")
ONLY=" No incluyas razonamiento, etiquetas <think> ni llamadas a herramientas. La respuesta debe comenzar directamente con un objeto JSON."
def parse(raw):
    t=raw.strip()
    if t.startswith(chr(96)*3):
        t=t[3:]
        if t.lower().startswith("json"): t=t[4:]
        t=t.strip()
        if t.endswith(chr(96)*3): t=t[:-3].strip()
    i=t.find("{")
    if i<0: return None
    try:
        v,_=json.JSONDecoder().raw_decode(t[i:])
        return v if isinstance(v,dict) else None
    except Exception: return None
def sig(f):
    return (str(f.get("subject_name","")).casefold().strip(),
            str(f.get("field","")).casefold().strip(),
            str(f.get("value","")).casefold().strip())
def evscore(p,e,original):
    if not isinstance(p,dict): return {"valid":False,"exact":False,"people":False,"tp":0,"fp":0,"fn":len(e["facts"]),"pe":0,"fe":0,"review":bool(e["review"]),"rd":False,"re":0}
    valid=all(k in p and isinstance(p[k],list) for k in ("persons","facts","review"))
    if not valid: return {"valid":False,"exact":False,"people":False,"tp":0,"fp":len(p.get("facts",[])),"fn":len(e["facts"]),"pe":0,"fe":0,"review":bool(e["review"]),"rd":False,"re":0}
    pp=p["persons"]; ff=p["facts"]; rr=p["review"]
    want={sig(x) for x in e["facts"]}
    got=[sig(x) for x in ff if isinstance(x,dict)]
    tp=sum(1 for x in got if x in want); fp=len(got)-tp; fn=len(want-set(got))
    names={str(x.get("name","")).casefold() for x in pp if isinstance(x,dict)}
    expected={str(x.get("name","")).casefold() for x in e["persons"]}
    pe=sum(1 for x in pp if not isinstance(x,dict) or not isinstance(x.get("evidence"),str) or not x["evidence"] or x["evidence"] not in original or str(x.get("name","")).casefold() not in x["evidence"].casefold())
    fe=sum(1 for x in ff if not isinstance(x,dict) or not isinstance(x.get("evidence"),str) or not x["evidence"] or x["evidence"] not in original or str(x.get("subject_name","")).casefold() not in x["evidence"].casefold())
    re=sum(1 for x in rr if not isinstance(x,dict) or not isinstance(x.get("evidence"),str) or (x["evidence"] and x["evidence"] not in original))
    exact=json.dumps({k:p[k] for k in ("persons","facts","review")},ensure_ascii=False,sort_keys=True)==json.dumps(e,ensure_ascii=False,sort_keys=True)
    return {"valid":True,"exact":exact,"people":names==expected,"tp":tp,"fp":fp,"fn":fn,"pe":pe,"fe":fe,"review":bool(e["review"]),"rd":bool(rr),"re":re}
if not torch.cuda.is_available(): raise RuntimeError("CUDA unavailable")
system=SYS.read_text(encoding="utf-8").strip()+RULE+ONLY
rows=[json.loads(x) for x in DATA.read_text(encoding="utf-8").splitlines() if x.strip()]
print("GPU",torch.cuda.get_device_name(0),"CASES",len(rows),"SYSTEM_CHARS",len(system),flush=True)
model,tok=FastLanguageModel.from_pretrained(model_name=str(V3),max_seq_length=768,dtype=torch.bfloat16,load_in_4bit=True)
model.load_adapter(str(V2),adapter_name="v2")
FastLanguageModel.for_inference(model)
agg={n:{"exact":0,"valid":0,"people":0,"tp":0,"fp":0,"fn":0,"pe":0,"fe":0,"review_needed":0,"review_found":0,"re":0} for n in ("v3","v2")}
cats={n:{} for n in ("v3","v2")}
start=time.time()
with OUT.open("w",encoding="utf-8") as w:
    for i,row in enumerate(rows):
        msgs=row["messages"]; original=msgs[1]["content"].split("ORIGINAL TEXT:"+chr(10),1)[1]
        expected=json.loads(msgs[2]["content"])
        prompt=tok.apply_chat_template([{"role":"system","content":system},msgs[1]],tokenize=False,add_generation_prompt=True)
        x=tok(prompt,return_tensors="pt",add_special_tokens=False).to("cuda")
        result={}
        for adapter,key in (("default","v3"),("v2","v2")):
            model.set_adapter(adapter)
            with torch.inference_mode():
                y=model.generate(**x,max_new_tokens=220,do_sample=False,use_cache=True,pad_token_id=tok.eos_token_id)
            raw=tok.decode(y[0][x["input_ids"].shape[1]:],skip_special_tokens=True).strip()
            parsed=parse(raw); m=evscore(parsed,expected,original); result[key]={"raw":raw,"parsed":parsed,"metrics":m}
            a=agg[key]
            for dest,src in (("exact","exact"),("valid","valid"),("people","people"),("tp","tp"),("fp","fp"),("fn","fn"),("pe","pe"),("fe","fe"),("re","re")): a[dest]+=int(m[src])
            a["review_needed"]+=int(m["review"]); a["review_found"]+=int(m["review"] and m["rd"])
            c=cats[key].setdefault(row["category"],{"n":0,"exact":0,"fp":0,"fn":0})
            c["n"]+=1; c["exact"]+=int(m["exact"]); c["fp"]+=m["fp"]; c["fn"]+=m["fn"]
        w.write(json.dumps({"i":i,"category":row["category"],"input":original,"expected":expected,"v3":result["v3"],"v2":result["v2"]},ensure_ascii=False)+chr(10)); w.flush()
        if i<6: print("CASE",i,row["category"],repr(original),"V3",repr(result["v3"]["raw"][:350]),"V2",repr(result["v2"]["raw"][:350]),flush=True)
        if (i+1)%5==0: print("PROGRESS",i+1,"/",len(rows),"V3 exact",agg["v3"]["exact"],"V2 exact",agg["v2"]["exact"],flush=True)
        del x,y
summary={"cases":len(rows),"system_chars":len(system),"elapsed_s":round(time.time()-start,1),"models":{},"categories":cats}
for name,a in agg.items():
    summary["models"][name]={**a,"exact_rate":round(a["exact"]/len(rows),4),"valid_rate":round(a["valid"]/len(rows),4),"fact_precision":round(a["tp"]/max(1,a["tp"]+a["fp"]),4),"fact_recall":round(a["tp"]/max(1,a["tp"]+a["fn"]),4),"review_detection":round(a["review_found"]/max(1,a["review_needed"]),4)}
SUMMARY.write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding="utf-8")
print("CHALLENGE_SUMMARY",json.dumps(summary,ensure_ascii=False),flush=True)