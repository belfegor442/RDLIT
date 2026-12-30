import json,torch,warnings
from pathlib import Path
from datasets import load_dataset
from unsloth import FastLanguageModel
warnings.filterwarnings('ignore')
ROOT=Path(r'D:\NorthAssembly\RDLIT\training'); A=ROOT/'adapters'/'rdlit-qwen3-4b-qlora-v1'
model,tok=FastLanguageModel.from_pretrained(model_name=str(A),max_seq_length=768,dtype=torch.bfloat16,load_in_4bit=True)
FastLanguageModel.for_inference(model)
ds=load_dataset('json',data_files=str(ROOT/'dataset'/'validation.jsonl'),split='train').select(range(4))
for i,row in enumerate(ds):
 prompt=tok.apply_chat_template(row['messages'][:2],tokenize=False,add_generation_prompt=True)
 x=tok(prompt,return_tensors='pt',add_special_tokens=False).to('cuda')
 with torch.inference_mode():
  y=model.generate(**x,max_new_tokens=140,do_sample=False,pad_token_id=tok.eos_token_id)
 print('ADAPTER',i,repr(tok.decode(y[0][x['input_ids'].shape[1]:],skip_special_tokens=True)[:500]),flush=True)
 try:
  with model.disable_adapter():
   with torch.inference_mode(): z=model.generate(**x,max_new_tokens=140,do_sample=False,pad_token_id=tok.eos_token_id)
  print('BASE',i,repr(tok.decode(z[0][x['input_ids'].shape[1]:],skip_special_tokens=True)[:500]),flush=True)
 except Exception as e: print('DISABLE_ADAPTER_ERROR',repr(e),flush=True)
 del x,y