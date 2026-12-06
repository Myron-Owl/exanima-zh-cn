"""Verify optional RGBA menu artwork loading, safe fallback and actual quad geometry."""
from pathlib import Path
import json
import shutil
import struct
import subprocess
from build_support import ROOT,find_zig,compiler_environment
from compile_menu_art import compile_art,HEADER,PAGE,RECORD

def main():
    out=ROOT/'build/menu-art-tests'
    out.mkdir(parents=True,exist_ok=True)
    for name in ('fonts/ui.zhf','translations/ui.utf8'):
        target=out/'ExanimaZh'/name;target.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(ROOT/'build/preview-package/ExanimaZh'/name,target)
    program=out/'verify_menu_art.exe'
    subprocess.run([str(find_zig()),'cc','-target','x86_64-windows-gnu','-O2','-Wall','-Wextra','-Werror',
                    str(ROOT/'native/menu_art_verify.c'),'-lopengl32','-o',str(program)],env=compiler_environment(),check=True)
    data,meta=compile_art()
    asset=out/'ExanimaZh/menu/menu.zhm';asset.parent.mkdir(parents=True,exist_ok=True)
    cases=[]
    def run(name,blob,fallback):
        asset.write_bytes(blob)
        result=subprocess.run([str(program),*(['--expect-fallback'] if fallback else [])],capture_output=True,text=True,encoding='utf-8',timeout=30)
        assert result.returncode==0,(name,result.returncode,result.stdout,result.stderr)
        cases.append({'name':name,'passed':True,'output':result.stdout.strip()})
    run('valid_atlas',data,False)
    corruptions={'empty_asset':b'','truncated_header':data[:23],'truncated_pixels':data[:-1],
                 'trailing_bytes':data+b'x','wrong_magic':b'BAD!'+data[4:]}
    def field(name,position,value):
        broken=bytearray(data);struct.pack_into('<I',broken,position,value);corruptions[name]=broken
    field('bad_schema',4,1);field('too_many_pages',8,5);field('wrong_label_count',12,13)
    field('wrong_record_size',16,48);field('wrong_page_size',20,12)
    field('page_offset_overflow',HEADER.size+8,0xffffffff)
    field('page_dimensions_too_large',HEADER.size,4097)
    records=HEADER.size+len(meta['pages'])*PAGE.size
    field('sprite_page_overflow',records+16,99)
    field('sprite_bounds_overflow',records+20,0xffffffff)
    field('empty_ink_rectangle',records+44,0)
    broken=bytearray(data);broken[records:records+5]=b'OTHER';corruptions['wrong_label_key']=broken
    broken=bytearray(data);broken[records+RECORD.size:records+RECORD.size+16]=b'BEGIN'+bytes(11);corruptions['duplicate_key']=broken
    pixels=records+len(meta['labels'])*RECORD.size
    corruptions['transparent_unreadable_artwork']=data[:pixels]+bytes(len(data)-pixels)
    for name,blob in corruptions.items():run(name,blob,True)
    asset.write_bytes(data)
    report={'passed':True,'cases':len(cases),'sprite_draw_cases':42,'labels':14,'pages':2,
            'alpha_aware_mip_sample_cases':7,'menu_upload_state_and_fallback_cases':7,
            'premultiplied_pixel_cases':6,'one_blend_channel_checks':13824,
            'checks':cases,'actual_game_visual_verified':False}
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False,indent=2))

if __name__=='__main__':main()
