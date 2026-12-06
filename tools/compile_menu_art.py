"""Encode generated menu PNG pixels and reviewed rectangles without editing the image."""
from pathlib import Path
import hashlib
import json
import struct
from PIL import Image

ROOT=Path(__file__).resolve().parents[1]
KEYS=('BEGIN','CONTINUE','ARENA','MANUAL','SETTINGS','EXIT','NEW CAREER','PRACTICE','BACK','VERSUS','NEW GAME','FORFEIT','NOVICE','EXPERT','VILLAGER','UNKNOWN')
TITLE_LABELS=(('VILLAGER','村民'),('UNKNOWN','无名者'))
HEADER=struct.Struct('<4s5I')
PAGE=struct.Struct('<4I')
RECORD=struct.Struct('<16s9I')

def compile_art():
    folder=ROOT/'assets/menu'
    meta=json.loads((folder/'menu-art.json').read_text(encoding='utf-8'))
    if meta['schema']!=2 or not 1<=len(meta['pages'])<=4:raise ValueError('Invalid menu page schema')
    images=[]
    for page in meta['pages']:
        path=folder/page['image']
        if path.parent.resolve()!=folder.resolve():raise ValueError('Menu image must be inside assets/menu')
        if hashlib.sha256(path.read_bytes()).hexdigest()!=page['image_sha256']:raise ValueError('Menu artwork hash mismatch')
        image=Image.open(path)
        if image.mode!='RGBA' or image.size!=(page['width'],page['height']):raise ValueError('Menu image must retain its generated RGBA dimensions')
        width,height=image.size
        if not 64<=width<=4096 or not 64<=height<=4096:raise ValueError('Menu image exceeds runtime texture limits')
        if image.getchannel('A').getextrema()[0]!=0:raise ValueError('Menu artwork must have actual transparency')
        images.append(image)
    if tuple(row['en'] for row in meta['labels'])!=KEYS:raise ValueError('Menu label set/order changed')
    if any(row['page']!=2 or row['zh']!=zh for row,(_,zh) in zip(meta['labels'][-2:],TITLE_LABELS)):
        raise ValueError('Background titles must retain their reviewed Chinese text on page 2')
    offset=HEADER.size+len(images)*PAGE.size+len(KEYS)*RECORD.size
    data=bytearray(HEADER.pack(b'ZHM1',2,len(images),len(KEYS),RECORD.size,PAGE.size))
    for image in images:
        size=image.width*image.height*4
        data.extend(PAGE.pack(image.width,image.height,offset,size));offset+=size
    if offset>32*1024*1024:raise ValueError('Menu atlas exceeds runtime byte limit')
    for row in meta['labels']:
        if not isinstance(row['page'],int) or not 0<=row['page']<len(images):raise ValueError('Invalid menu sprite page')
        width,height=images[row['page']].size
        x,y,right,bottom=row['rect'];ix,iy,ir,ib=row['ink_rect']
        if not (0<=x<=ix<ir<=right<=width and 0<=y<=iy<ib<=bottom<=height):
            raise ValueError('Menu sprite rectangle out of bounds')
        name=row['en'].encode('ascii')
        if len(name)>=16:raise ValueError('Menu source key too long')
        data.extend(RECORD.pack(name,row['page'],x,y,right-x,bottom-y,ix-x,iy-y,ir-ix,ib-iy))
    for image in images:data.extend(image.tobytes())
    return bytes(data),meta

def main():
    data,meta=compile_art()
    target=ROOT/'build/menu-art/menu.zhm'
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_bytes(data)
    print(json.dumps({'file':str(target),'labels':len(meta['labels']),'pages':len(meta['pages']),
                      'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest()},indent=2))

if __name__=='__main__':main()
