"""Test the optional title renderer with owned PE fixtures and optional read-only EXEs."""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import subprocess
from build_support import ROOT, find_zig, compiler_environment

OUT=ROOT/'build/menu-detection-tests'
DRAW_REFS=[(51,'param',32),(60,'call',0),(115,'param',24),(155,'constant',0),
           (167,'constant',1),(183,'constant',2),(191,'constant',3),(211,'param',4),
           (220,'call',2),(228,'param',12),(244,'call',3),(257,'call',2),
           (269,'call',3),(281,'param',0),(290,'call',2),(298,'param',8),
           (311,'call',3),(323,'param',4),(335,'param',0),(340,'call',2),
           (348,'param',12),(364,'param',8),(373,'call',3),(388,'param',0),(417,'call',1)]
WIDTH_REFS=[(48,'param',24),(60,'param',0),(82,'param',40)]
DRAW_ANCHOR=bytes.fromhex('5357564154488d642498660f7f742420')
WIDTH_ANCHOR=bytes.fromhex('31c04889ca4885c97404488b52f883fa')


def owned_body(size,anchor,refs):
    # Owned inert test bytes; not recovered game functions and never executed.
    body=bytearray(b'\x90'*size)
    body[:len(anchor)]=anchor
    for offset,_,_ in refs:body[offset:offset+4]=bytes(4)
    body[-1]=0xc3
    return body


def fixture(delta=0,draw_shift=0,width_shift=0,params_shift=0):
    sections=[(b'.text',0x1000+delta,0x4000,0x400,0x60000000),
              (b'.rdata',0x5000+delta,0x1000,0x4400,0x40000000),
              (b'.data',0x6000+delta,0x2000,0x5400,0xc0000000),
              (b'.pdata',0x8000+delta,0x1000,0x7400,0x40000000)]
    data=bytearray(0x8400);data[:2]=b'MZ';struct.pack_into('<I',data,0x3c,0x80)
    data[0x80:0x84]=b'PE\0\0';struct.pack_into('<HH',data,0x84,0x8664,4)
    struct.pack_into('<HH',data,0x94,0xf0,0x22);opt=0x98
    struct.pack_into('<H',data,opt,0x20b);struct.pack_into('<Q',data,opt+24,0x140000000)
    struct.pack_into('<II',data,opt+32,0x1000,0x200)
    struct.pack_into('<II',data,opt+56,0x10000+delta,0x400);struct.pack_into('<I',data,opt+108,16)
    for i,(name,rva,size,raw,flags) in enumerate(sections):
        at=opt+0xf0+i*40;data[at:at+8]=name.ljust(8,b'\0')
        struct.pack_into('<4I',data,at+8,size,rva,size,raw);struct.pack_into('<I',data,at+36,flags)
    def offset(rva):
        for _,start,size,raw,_ in sections:
            if start<=rva<start+size:return raw+rva-start
        raise ValueError(hex(rva))
    draw,width,params=0x1300+delta+draw_shift,0x1200+delta+width_shift,0x6200+delta+params_shift
    calls=[0x3000+delta,0x3100+delta,0x3200+delta,0x3300+delta]
    constants=[0x5100+delta+i*4 for i in range(4)]
    for rva,value in zip(constants,(0x40800000,0x3e800000,0x3e000000,0x3f600000)):
        struct.pack_into('<I',data,offset(rva),value)
    def place(start,body,refs):
        code=bytearray(body)
        for at,kind,value in refs:
            target=params+value if kind=='param' else calls[value] if kind=='call' else constants[value]
            struct.pack_into('<i',code,at,target-(start+at+4))
        data[offset(start):offset(start)+len(code)]=code
    place(draw,owned_body(463,DRAW_ANCHOR,DRAW_REFS),DRAW_REFS)
    place(width,owned_body(89,WIDTH_ANCHOR,WIDTH_REFS),WIDTH_REFS)
    for rva in calls:data[offset(rva)]=0xc3
    struct.pack_into('<3I',data,offset(0x8000+delta),draw,draw+463,0x5000+delta)
    struct.pack_into('<II',data,opt+136,0x8000+delta,12)
    return data,dict(draw=draw,width=width,params=params,calls=calls,constants=constants),offset,place


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zig')
    parser.add_argument('--game-exe',type=Path,action='append',default=[])
    args=parser.parse_args();OUT.mkdir(parents=True,exist_ok=True)
    zig=find_zig(args.zig);env=compiler_environment()
    def compile_program(destination,test=False,core=False):
        command=[str(zig),'cc','-target','x86_64-windows-gnu','-municode','-O2','-Wall','-Wextra','-Werror']
        if test:
            for name,size,anchor,refs in (('DRAW',463,DRAW_ANCHOR,DRAW_REFS),('WIDTH',89,WIDTH_ANCHOR,WIDTH_REFS)):
                digest=hashlib.sha256(owned_body(size,anchor,refs)).hexdigest()
                command.append(f'-DZH_MENU_TEST_{name}_HASH="{digest}"')
        command += [str(ROOT/'native'/('compatibility_verify.c' if core else 'menu_detection_verify.c')),
                    str(ROOT/'native/compatibility.c'),'-lbcrypt','-o',str(destination)]
        subprocess.run(command,env=env,check=True,cwd=ROOT)
    production,owned=OUT/'menu_detection_verify.exe',OUT/'owned_menu_detection_verify.exe'
    compile_program(production);compile_program(owned,test=True)
    cases=[]
    def run(name,data,expected,compatible=True):
        target=OUT/(name+'.bin');target.write_bytes(data)
        proc=subprocess.run([str(owned),str(target),*map(str,expected['calls']),'--mapped-test'],capture_output=True,text=True,encoding='utf-8',timeout=30)
        result=json.loads(proc.stdout)
        assert result['compatible']==compatible,(name,result,proc.stderr)
        if compatible:
            assert [result[k+'_rva'] for k in ('draw','width','params')]==[expected[k] for k in ('draw','width','params')]
            assert result['mapped_memory_checks'] and proc.returncode==0
        else:assert result['failure_output_unchanged'] and proc.returncode!=0
        cases.append(dict(name=name,**result))
    for name,options in (('owned_fixture',{}),('uniform_relocation',{'delta':0x2000}),
                         ('independent_relocation',{'draw_shift':0x400,'width_shift':0x180,'params_shift':0x100})):
        data,expected,_,_=fixture(**options);run(name,data,expected)
    data,expected,offset,place=fixture()
    for name,node,at in (('draw_body_changed','draw',100),('width_body_changed','width',70)):
        changed=bytearray(data);changed[offset(expected[node])+at]^=1;run(name,changed,expected,False)
    for name,node,field,target in (('call_role_changed','draw',60,expected['calls'][1]),
                                    ('draw_parameter_relation_changed','draw',211,expected['params']+8),
                                    ('width_parameter_relation_changed','width',48,expected['params']+32)):
        changed=bytearray(data);struct.pack_into('<i',changed,offset(expected[node])+field,target-(expected[node]+field+4));run(name,changed,expected,False)
    changed=bytearray(data);changed[offset(expected['constants'][0])]^=1;run('readonly_literal_changed',changed,expected,False)
    changed=bytearray(data);struct.pack_into('<I',changed,0x98+0xf0+2*40+36,0x40000000);run('readonly_parameter_storage',changed,expected,False)
    changed=bytearray(data);struct.pack_into('<I',changed,0x98+0xf0+40+36,0xc0000000);run('writable_literal_storage',changed,expected,False)
    changed,changed_expected,_,_=fixture(params_shift=0x1d00);run('parameter_table_crosses_section',changed,changed_expected,False)
    duplicate,expected,offset,place=fixture();place(0x1800,owned_body(463,DRAW_ANCHOR,DRAW_REFS),DRAW_REFS)
    struct.pack_into('<3I',duplicate,offset(0x8000)+12,0x1800,0x1800+463,0x5000)
    struct.pack_into('<I',duplicate,0x98+140,24);run('duplicate_draw_refused',duplicate,expected,False)
    duplicate,expected,offset,place=fixture();place(0x1600,owned_body(89,WIDTH_ANCHOR,WIDTH_REFS),WIDTH_REFS)
    run('duplicate_width_refused',duplicate,expected,False)
    changed=bytearray(data);changed[:2]=b'NO';run('invalid_pe_refused',changed,expected,False)
    run('truncated_pe_refused',data[:64],expected,False)
    collapsed=dict(expected,calls=[expected['calls'][0]]*4);run('collapsed_helper_roles_refused',data,collapsed,False)
    actual=[]
    if args.game_exe:
        core=OUT/'base_compatibility_verify.exe';compile_program(core,core=True)
        for path in args.game_exe:
            proc=subprocess.run([str(core),str(path),str(ROOT/'build/compatibility.zhc'),'--mapped-test'],capture_output=True,text=True,encoding='utf-8',timeout=30)
            verified=json.loads(proc.stdout);assert proc.returncode==0 and verified['compatible'],verified
            calls=verified['layout'][1:5]
            proc=subprocess.run([str(production),str(path),*map(str,calls),'--mapped-test'],capture_output=True,text=True,encoding='utf-8',timeout=30)
            result=json.loads(proc.stdout);assert proc.returncode==0 and result['compatible'] and result['mapped_memory_checks'],result
            actual.append(dict(file=str(path),sha256=hashlib.sha256(path.read_bytes()).hexdigest(),**result))
    report={'passed':True,'owned_cases':len(cases),'loaded_mutations_tested_in_each_positive_case':3,
            'cases':cases,'actual_executables':actual,'game_executed_or_modified':False,
            'scope':'Optional menu renderer only; does not relax or replace the immutable 22-function text contract.'}
    (OUT/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(report,ensure_ascii=False,indent=2));return 0


if __name__=='__main__':raise SystemExit(main())
