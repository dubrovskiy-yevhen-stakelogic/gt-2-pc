"""Check that a course-side export changes culling only, retaining every authored triangle."""
import argparse,collections,hashlib,json,struct
from pathlib import Path

def signature(path):
    doc=json.loads(path.read_text());buffers=[(path.parent/b['uri']).read_bytes() for b in doc['buffers']]
    def data(index):
        a=doc['accessors'][index];v=doc['bufferViews'][a['bufferView']]
        n={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']];size=n*4
        assert a['componentType']==5126,'Expected float source attributes'
        start=v.get('byteOffset',0)+a.get('byteOffset',0);stride=v.get('byteStride',size);blob=buffers[v['buffer']]
        return [blob[start+i*stride:start+i*stride+size] for i in range(a['count'])]
    triangles=collections.Counter();sided=0
    for mesh in doc['meshes']:
        for p in mesh['primitives']:
            assert 'indices' not in p,'Expected expanded source course triangles'
            m=dict(doc['materials'][p['material']]);sided+=not m.pop('doubleSided',False);m.pop('name',None)
            state=json.dumps([p.get('extras'),m],sort_keys=True).encode();attributes=[data(ai) for name,ai in sorted(p['attributes'].items())]
            for i in range(0,len(attributes[0]),3):
                h=hashlib.sha256(state)
                for a in attributes:h.update(b''.join(a[i:i+3]))
                triangles[h.digest()]+=1
    images=[hashlib.sha256((path.parent/i['uri']).read_bytes()).hexdigest() for i in doc['images']]
    return triangles,images,doc['extras']['gt4CourseLighting'],sided

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('before',type=Path);ap.add_argument('after',type=Path);a=ap.parse_args()
    before=signature(a.before);after=signature(a.after)
    if before[:3]!=after[:3]:raise SystemExit('FAIL: authored triangle attributes, materials, images or lighting changed')
    print(json.dumps({'passed':True,'triangles':sum(before[0].values()),'images':len(before[1]),'sidedPrimitivesBefore':before[3],'sidedPrimitivesAfter':after[3]}))
if __name__=='__main__':main()
