import json,re,time,torch,warnings
from pathlib import Path
from datasets import load_dataset
from unsloth import FastLanguageModel
warnings.filterwarnings('ignore')
ROOT=Path(r'D:\NorthAssembly\RDLIT\training'); ADAPTER=ROOT/'adapters'/'rdlit-qwen3-4b-qlora-v1'; OUT=ROOT/'evaluation'/'qlora-v1-diagnostic-nobos.jsonl'; OUT.parent.mkdir(parents=True,exist_ok=True)
model,tokenizer=FastLanguageModel.from_pretrained(model_name=str(ADAPTER),max_seq_length=768,dtype=torch.bfloat16,load_in_4bit=True)
FastLanguageModel.for_inference(model)
try: model.generation_config.max_length=None
except: pass
ds=load_dataset('json',data_files=str(ROOT/'dataset'/'validation.jsonl'),split='train').select(range(24))
exact=0; parsefail=0; totalfacts=0; goodfacts=0; start=time.time()
with OUT.open('w',encoding='utf-8') as w:
 for i,row in enumerate(ds):
  msgs=row['messages']; original=msgs[1]['content'].split('ORIGINAL TEXT:\n',1)[1]; expected=json.loads(msgs[2]['content'])
  prompt=tokenizer.apply_chat_template(msgs[:2],tokenize=False,add_generation_prompt=True,enable_thinking=False)
  x=tokenizer(prompt,return_tensors='pt',add_special_tokens=False).to('cuda')
  with torch.inference_mode(): y=model.generate(**x,max_new_tokens=120,do_sample=False,use_cache=True,pad_token_id=tokenizer.eos_token_id)
  raw=tokenizer.decode(y[0][x['input_ids'].shape[1]:],skip_special_tokens=True).strip()
  clean=re.sub(r'^```(?:json)?\s*|\s*```$','',raw,flags=re.I).strip(); parsed=None
  try:
   m=re.search(r'\{.*\}',clean,re.S)
   if m: parsed=json.loads(m.group(0))
  except: pass
  isexact=bool(parsed and all(parsed.get(k)==expected.get(k) for k in ['persons','facts','review']))
  exact+=int(isexact); parsefail+=int(parsed is None)
  if parsed:
   for f in parsed.get('facts',[]):
    totalfacts+=1
    if f in expected.get('facts',[]) and f.get('evidence','') in original: goodfacts+=1
  rec={'index':i,'input':original,'expected':expected,'raw_output':raw,'parsed':parsed,'exact_match':isexact}
  w.write(json.dumps(rec,ensure_ascii=False)+'\n'); w.flush()
  if i<4: print('SAMPLE',i,'INPUT=',original,'\nEXPECTED=',json.dumps(expected,ensure_ascii=False),'\nRAW=',raw[:1200],flush=True)
  if (i+1)%4==0: print(f'PROGRESS {i+1}/24 exact={exact} parse_fail={parsefail}',flush=True)
  del x,y
summary={'examples':len(ds),'exact_match':exact,'exact_rate':round(exact/len(ds),3),'parse_failures':parsefail,'fact_predictions':totalfacts,'correct_fact_predictions':goodfacts,'elapsed_s':round(time.time()-start,1)}
(ROOT/'evaluation'/'qlora-v1-diagnostic-nobos-summary.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding='utf-8')
print('DIAGNOSTIC_SUMMARY',json.dumps(summary),flush=True)