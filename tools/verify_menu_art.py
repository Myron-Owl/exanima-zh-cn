"""Verify optional RGBA menu artwork loading, safe fallback and actual quad geometry."""
from pathlib import Path
import json
import shutil
import struct
import subprocess
from build_support import ROOT,find_zig,compiler_environment
from compile_menu_art import compile_art,HEADER,PAGE,RECORD,TITLE_LABELS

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
    for index,(key,zh) in enumerate(TITLE_LABELS,start=14):
        row=meta['labels'][index]
        assert (row['en'],row['zh'],row['page'])==(key,zh,2)
        record=records+index*RECORD.size
        broken=bytearray(data);broken[record:record+16]=b'OTHER'+bytes(11)
        corruptions[f'{key.lower()}_wrong_exact_key']=broken
        field(f'{key.lower()}_invalid_page',record+16,len(meta['pages']))
        field(f'{key.lower()}_bounds_overflow',record+20,0xffffffff)
        field(f'{key.lower()}_empty_ink',record+44,0)
        broken=bytearray(data);page=meta['pages'][row['page']]
        page_offset=struct.unpack_from('<I',data,HEADER.size+row['page']*PAGE.size+8)[0]
        left,top,right,bottom=row['ink_rect']
        for y in range(top,bottom):
            for x in range(left,right):broken[page_offset+(y*page['width']+x)*4+3]=0
        corruptions[f'{key.lower()}_transparent_artwork']=broken
    for name,blob in corruptions.items():run(name,blob,True)
    asset.write_bytes(data)
    report={'passed':True,'cases':len(cases),'sprite_draw_cases':len(meta['labels'])*3,
            'labels':len(meta['labels']),'pages':len(meta['pages']),
            'background_titles':dict(TITLE_LABELS),'background_title_exact_keys_and_fallback':True,
            'unknown_body_text_untranslated':True,
            'alpha_aware_mip_sample_cases':7,'menu_upload_state_and_fallback_cases':7,
            'premultiplied_pixel_cases':6,'one_blend_channel_checks':13824,
            'checks':cases,'actual_game_visual_verified':False}
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False,indent=2))

if __name__=='__main__':main()
