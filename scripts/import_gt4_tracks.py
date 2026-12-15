"""Owned-disc GT4 course -> GT2 mod course. No game data distributed.
Physics geometry is converted independently of the drawable MDLS scenery.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import zlib
import gt4_course_source as source


def nearest_segment(p, points):
    best = (float('inf'), 0)
    for i, a in enumerate(points):
        b = points[(i + 1) % len(points)]
        dx, dz = b[0]-a[0], b[2]-a[2]
        t = max(0., min(1., ((p[0]-a[0])*dx+(p[2]-a[2])*dz)/(dx*dx+dz*dz or 1)))
        d = (p[0]-a[0]-t*dx)**2+(p[2]-a[2]-t*dz)**2+(p[1]-a[1]-t*(b[1]-a[1]))**2
        if d < best[0]: best = (d, i)
    return best[1]


class SegmentIndex:
    """Exact nearest 3D polyline segment with bounding-box pruning."""
    def __init__(self,points):
        self.points=points;self.nodes=[];n=len(points)
        def build(ids):
            lo=[min(min(points[i][k],points[(i+1)%n][k]) for i in ids) for k in range(3)]
            hi=[max(max(points[i][k],points[(i+1)%n][k]) for i in ids) for k in range(3)]
            at=len(self.nodes);self.nodes.append(None)
            if len(ids)<=8:self.nodes[at]=(lo,hi,None,None,ids)
            else:
                axis=max(range(3),key=lambda k:hi[k]-lo[k]);ids.sort(key=lambda i:points[i][axis]+points[(i+1)%n][axis]);mid=len(ids)//2
                left,right=build(ids[:mid]),build(ids[mid:]);self.nodes[at]=(lo,hi,left,right,None)
            return at
        build(list(range(n)))
    def __call__(self,p):
        import heapq
        best=float('inf');chosen=0;queue=[(0.,0)];n=len(self.points)
        while queue:
            lower,at=heapq.heappop(queue)
            if lower>best:break
            lo,hi,left,right,ids=self.nodes[at]
            if ids is not None:
                for i in ids:
                    a,b=self.points[i],self.points[(i+1)%n];delta=[b[k]-a[k] for k in range(3)]
                    t=max(0.,min(1.,sum((p[k]-a[k])*delta[k] for k in range(3))/(sum(v*v for v in delta) or 1)))
                    d=sum((p[k]-a[k]-t*delta[k])**2 for k in range(3))
                    if d<best or d==best and i<chosen:best=d;chosen=i
            else:
                for child in (left,right):
                    low,high,*_=self.nodes[child];d=sum(max(low[k]-p[k],0,p[k]-high[k])**2 for k in range(3))
                    if d<=best:heapq.heappush(queue,(d,child))
        return chosen


def make_course(name, r, step=12., ad=None):
    if name=='fisco_slalom':raise ValueError('Open licence slalom is not a closed race course')
    # Large GT4 collision triangles need subdivision before the GT2 local s16
    # representation. Keep the exact plane and surface; drawable meshes are untouched.
    todo=list(r['tris']);r={**r,'verts':list(r['verts']),'tris':[]}
    while todo:
        t=todo.pop();vs=[r['verts'][i] for i in t[:3]]
        lengths=[(vs[i][0]-vs[(i+1)%3][0])**2+(vs[i][2]-vs[(i+1)%3][2])**2 for i in range(3)]
        edge=max(range(3),key=lengths.__getitem__)
        if lengths[edge]<=128**2:r['tris'].append(t);continue
        a,b,c=t[edge],t[(edge+1)%3],t[(edge+2)%3];mid=len(r['verts'])
        r['verts'].append(tuple((r['verts'][a][k]+r['verts'][b][k])*.5 for k in range(3)))
        todo.extend(((a,mid,c,*t[3:]),(mid,b,c,*t[3:])))
    # Some licence layouts place the start inside a signed-distance centreline.
    cl = sorted(({**c,'dist':c['dist']%r['length']} for c in r['centerline']), key=lambda c:c['dist'])
    cl=list({round(c['dist'],4):c for c in cl}.values())
    if len(cl)<3 or not r['grid']: raise ValueError('Course has no closed driving layout/start grid')
    points, distances, route_edges = [], [], []
    count=math.ceil(r['length']/step)
    for j in range(count):
        d=j*r['length']/count
        i=max((i for i,c in enumerate(cl) if c['dist']<=d),default=len(cl)-1)
        a,b=cl[i],cl[(i+1)%len(cl)]
        span=(b['dist']-a['dist'])%r['length']
        t=((d-a['dist'])%r['length'])/span
        points.append([a['mid'][k]*(1-t)+b['mid'][k]*t for k in range(3)])
        distances.append(d)
        route_edges.append([[a[side][k]*(1-t)+b[side][k]*t for k in range(3)] for side in ('left','right')])
    n=len(points)
    locate=SegmentIndex(points)
    groups=[[] for _ in points]
    for ti,t in enumerate(r['tris']):
        p=[sum(r['verts'][v][k] for v in t[:3])/3 for k in range(3)]
        owner=locate(p)
        if math.hypot(p[0]-points[owner][0],p[2]-points[owner][2])<=384:
            groups[owner].append(ti)
    walls=[[] for _ in points]
    for wi,w in enumerate(r['walls']):
        ni=wi+1+(w[3] if w[3]<0 else 0)
        if ni>=len(r['walls']): continue
        b=r['walls'][ni]
        pieces=max(1,math.ceil(math.hypot(b[0]-w[0],b[2]-w[2])/64))
        for part in range(pieces):
            a0=tuple(w[k]+(b[k]-w[k])*part/pieces for k in range(3))
            b0=tuple(w[k]+(b[k]-w[k])*(part+1)/pieces for k in range(3))
            mid=[(a0[k]+b0[k])*.5 for k in range(3)];owner=locate(mid)
            if math.hypot(mid[0]-points[owner][0],mid[2]-points[owner][2])<=384:walls[owner].append((a0,b0))
    chunks=[]
    for i,p in enumerate(points):
        verts=[]; indices={}
        def vertex(v):
            q=tuple(round(x*64) for x in v[:3])
            if q not in indices: indices[q]=len(verts); verts.append(q)
            return indices[q]
        polys=[]
        for ti in groups[i]:
            t=r['tris'][ti]; vv=[r['verts'][v] for v in t[:3]]
            # GT2's NCLIP lookup accepts clockwise triangles in X/Z.
            area=(vv[1][0]-vv[0][0])*(vv[2][2]-vv[0][2])-(vv[1][2]-vv[0][2])*(vv[2][0]-vv[0][0])
            q=[[round(x*64) for x in v] for v in vv]
            area=(q[1][0]-q[0][0])*(q[2][2]-q[0][2])-(q[1][2]-q[0][2])*(q[2][0]-q[0][0])
            if area==0: continue
            if area>0: vv[1],vv[2]=vv[2],vv[1]
            ix=[vertex(v) for v in vv]; surf=t[3]&31
            # GT4 RNW4 classes: crs.md, CORE 00369888 / 00622430.
            # Hard-surface variants map to GT2 tarmac/guide; retain loose traps.
            mapping={0:0,1:1,2:2,3:3,4:4,5:5,7:0,8:0,9:0,10:1,11:1,12:1}
            if surf not in mapping: raise ValueError(f'Unmapped GT4 surface {surf}; refusing silent asphalt fallback')
            target=6 if (t[4]&2 and surf in (0,1,7,9,10,11,12)) else mapping[surf]
            flags=target*32+(8 if surf in (2,3,4,6) else 0)
            polys.append([32,0,*ix,0,0,flags,('606060','c0a0a0','487838','aa9970','908070','a09070','506070')[target]])
        boundaries=[]
        for a,b in walls[i]:
            dx,dz=b[0]-a[0],b[2]-a[2]; length=math.hypot(dx,dz)
            if length<0.001: continue
            # GT2 walls are one-sided: positive (dz,-dx) half-plane is the road.
            # RNW4 winding already names the drivable half-plane. Do not flip
            # against the centreline: islands and overlapping roads invalidate it.
            boundaries.append([vertex(a),vertex(b),round(-dz/length*4096),round(dx/length*4096)])
        if len(verts)>65536 or len(polys)>65536: raise ValueError(f'Chunk {i}: exceeds native 16-bit geometry index limit')
        if not verts: vertex(p)
        low=[min(v[k] for v in verts) for k in (0,2)]
        high=[max(v[k] for v in verts) for k in (0,2)]
        shifts=[max(0,math.ceil(math.log2(max(1,(high[k]-low[k]+1)/4)))) for k in range(2)]
        cells=[[] for _ in range(16)]
        for pi,poly in enumerate(polys):
            vv=[verts[v] for v in poly[2:5]]
            for z in range(4):
                for x in range(4):
                    if all(min(v[axis] for v in vv)<=low[k]+((coord+1)<<shifts[k]) and max(v[axis] for v in vv)>=low[k]+(coord<<shifts[k]) for k,axis,coord in ((0,0,x),(1,2,z))): cells[z*4+x].append(pi)
        before,after=points[(i-1)%n],points[(i+1)%n]
        dx,dz=after[0]-before[0],after[2]-before[2]; length=math.hypot(dx,dz)
        road={'vertices':[c for v in verts for c in v], 'polygons':polys}
        chunks.append(dict(prev=(i-1)%n,next=(i+1)%n,distance=distances[i],weightNext=4096,weightThis=4096,vcoord=round(distances[i]),origin=p,routeLeft=route_edges[i][0],routeRight=route_edges[i][1],direction=[round(dx/length*4096),0,round(dz/length*4096)],centre=[round((low[0]+high[0])/8192)*64,0,round((low[1]+high[1])/8192)*64],sceneryMask=0,renderList=[(i+j)%n for j in range(-16,17)],road=road,walls=boundaries,surfaceGrid=dict(origin=low,shift=shifts,cells=cells),billboards=[],lightCount=0,mirror={'vertices':[],'polygons':[]}))
    lines=make_race_lines(points,distances,r['length'])
    if ad is not None:lines=source_race_lines(ad,lines)
    base_name=name.removeprefix('r_')
    night=base_name in ('route5','route5_club','hongkong','paris_rally','paris_tarmac')
    hard=sum((t[3]&31)==0 for t in r['tris']);dirt=sum((t[3]&31)==5 for t in r['tris'])
    course_flags=64 | (1 if night else 0) | (4 if dirt>hard else 0)
    return dict(format='gt2pc-track',version=1,heightAwareContacts=True,course='gt4_'+name,assets={'texturePack':'../empty.trp'},info=dict(name='GT4 '+name.title(),flags=course_flags,backdrop=''),start=dict(angle=(180-math.degrees(r['grid'][0][3])+180)%360-180,grid=[list(g[:3]) for g in r['grid']]),uvTable=[],courseLength=r['length'],chunks=chunks,scenery=dict(models=[],lods=[],instances=[]),race=dict(startLines=[0],listCount=7,lists=lines),replayCameras=None,objects=[])


def source_race_lines(ad,fallback):
    block=ad.get('adln')
    if not block or len(block['lines'])<7 or not block['lines'][6]:raise ValueError('Course has no supported ADLN racing line')
    result=list(fallback)
    for index in (1,2,3,6):
        line=block['lines'][index] or block['lines'][6]
        if len(line)>254:raise ValueError('ADLN exceeds GT2 AI section index')
        converted=[]
        for i,p in enumerate(line):
            q=line[(i+1)%len(line)];heading=round(p['heading']*4096/math.tau)%4096
            radius=p['f18'] if p['flag'] else 0.0
            if abs(radius)>2000:radius=0.0
            if radius:
                # Refit to the quantized GT2 tangent so the arc still ends at q.
                # Keeping GT4's float radius with a 12-bit tangent displaces long
                # arcs by metres (Nurburgring contains a 181 km near-straight arc).
                dx,dy=q['x']-p['x'],p['z']-q['z'];angle=heading*math.tau/4096
                dot=dx*math.cos(angle)+dy*math.sin(angle)
                fitted=-(dx*dx+dy*dy)/(2*dot) if abs(dot)>1e-8 else 0.0
                radius=fitted if fitted*radius>0 and abs(fitted)<=2000 else 0.0
            converted.append([int(radius!=0),p['x'],p['z'],radius,heading])
        result[index]=converted
    if block['lines'][5]:
        result[5]=[[int(p['flag']!=0),p['x'],p['z'],p['f18'],round(p['heading']*4096/math.tau)%4096] for p in block['lines'][5]]
    return result


def make_race_lines(points,distances,length):
    # GT2 stores aiSection in one byte. Collision chunks may be numerous, AI
    # sections must stay below 256; retain turns rather than decimating uniformly.
    if len(points)>240:
        import heapq
        count=len(points);anchors={0,count//2}
        anchors.update(i for i,d in enumerate(distances) if d<220 or d>length-180)
        if len(anchors)>100:anchors={0,count//2}|set(sorted(anchors)[::2])
        heap=[]
        def segment(a,b):
            aa=points[a%count];bb=points[b%count];dx,dz=bb[0]-aa[0],bb[2]-aa[2];norm=dx*dx+dz*dz or 1
            best=(-1,None)
            for j in range(a+1,b):
                q=points[j%count];t=max(0,min(1,((q[0]-aa[0])*dx+(q[2]-aa[2])*dz)/norm));error=(q[0]-aa[0]-t*dx)**2+(q[2]-aa[2]-t*dz)**2
                if error>best[0]:best=(error,j)
            if best[1] is not None:heapq.heappush(heap,(-best[0],a,b,best[1]))
        order=sorted(anchors)
        for a,b in zip(order,order[1:]+[count]):segment(a,b)
        while heap and len(anchors)<240:
            error,a,b,j=heapq.heappop(heap)
            if -error<.04:break
            anchors.add(j%count);segment(a,j);segment(j,b)
        order=sorted(anchors);points=[points[i] for i in order];distances=[distances[i] for i in order]
    n=len(points)
    def record(p,prev,nxt):
        dx,dz=nxt[0]-prev[0],nxt[2]-prev[2]
        heading=round(math.atan2(-dx,-dz)*4096/(2*math.pi))%4096
        ax,az=p[0]-prev[0],p[2]-prev[2]; bx,bz=nxt[0]-p[0],nxt[2]-p[2]
        cross=ax*bz-az*bx
        radius=math.hypot(ax,az)*math.hypot(bx,bz)*math.hypot(dx,dz)/(-2*cross) if abs(cross)>1e-5 else 0
        if abs(radius)>2000:radius=0 # Near-straight arcs magnify 12-bit heading rounding into full turns.
        if radius:
            # Uneven adaptive samples need the circle tangent at p, not the
            # prev->next chord direction, which points outside tight corners.
            ux,uz=p[0]-prev[0],p[2]-prev[2];vx,vz=nxt[0]-prev[0],nxt[2]-prev[2]
            det=2*(ux*vz-uz*vx)
            if abs(det)>1e-8:
                cx=prev[0]+((ux*ux+uz*uz)*vz-(vx*vx+vz*vz)*uz)/det
                cz=prev[2]+(ux*(vx*vx+vz*vz)-vx*(ux*ux+uz*uz))/det
                rx,rz=p[0]-cx,p[2]-cz;tx,tz=(-rz,rx) if det>0 else (rz,-rx)
                heading=round(math.atan2(-tx,-tz)*4096/(2*math.pi))%4096
        return [int(abs(radius)>0.1),p[0],p[2],radius,heading]
    # Keep AI samples inside each chunk, away from its quantized start plane.
    # Otherwise the first sample can wrap to courseLength and corrupt line lookup.
    ai_points=[[p[k]+(points[(i+1)%n][k]-p[k])*min(.125,1.5/(math.hypot(points[(i+1)%n][0]-p[0],points[(i+1)%n][2]-p[2]) or 1)) for k in range(3)] for i,p in enumerate(points)]
    line=[record(p,ai_points[(i-1)%n],ai_points[(i+1)%n]) for i,p in enumerate(ai_points)]
    lanes=[]
    for offset in (1.5,-1.5):
        lane=[]
        for i,p in enumerate(ai_points):
            a,b=ai_points[(i-1)%n],ai_points[(i+1)%n];dx,dz=b[0]-a[0],b[2]-a[2];norm=math.hypot(dx,dz) or 1
            lane.append([p[0]+offset*dz/norm,p[1],p[2]-offset*dx/norm])
        lanes.append([record(p,lane[(i-1)%n],lane[(i+1)%n]) for i,p in enumerate(lane)])
    grid_line=[line[i] for i,d in enumerate(distances) if d>length-160]+[line[i] for i,d in enumerate(distances) if d<200]
    return [None,lanes[0],lanes[1],line,grid_line,[[0,*p[1:3],0,p[4]] for p in line],line]


def read_iso(iso,names,rooted=False,optional=False):
    import gt4_iso
    with iso.open('rb') as f:
        inv=gt4_iso.inventory(f)
        expected=json.loads(Path(__file__).with_name('gt4_profiles.json').read_text())['discTocSha256']
        if inv['toc_fingerprint_sha256']!=expected: raise ValueError('Unsupported GT4 disc revision')
        result={}
        for name in names:
            e=next((e for e in inv['entries'] if e['path']==(name if rooted else 'crs/'+name) and e['kind']),None)
            if not e:
                if optional:continue
                raise ValueError('Missing course '+name)
            if max(e['stored_size'],e['size'])>64*1024*1024: raise ValueError('Course exceeds size limit')
            data=gt4_iso.read_at(f,e['offset'],e['stored_size'])
            if e['kind']==2:
                if data[:4]!=bytes.fromhex('c5eef7ff'): raise ValueError('Bad compressed header')
                dec=zlib.decompressobj(-15); data=dec.decompress(data[8:],e['size']+1)
                if dec.unconsumed_tail: raise ValueError('Expanded course too large')
            if len(data)!=e['size']: raise ValueError('Course size mismatch')
            result[name]=data
        return result


def export_driver_data(root, name, raw, ai, sections):
    for slot, folder, ext, magic in [(55, 'surfaces', '.rnw4', b'RNW4'), (32, 'environments', '.env0', b'Env0')]:
        section = sections[slot]
        offset = section['offset']
        data = raw[offset:offset+section['size']]
        if not data.startswith(magic) or (slot == 32 and len(data) < 2048):
            raise ValueError('Invalid native course section: '+name)
        (root/folder/(name+ext)).write_bytes(data)
    (root/'vol/crs'/(name+'.ad')).write_bytes(ai)


def export_course(task):
    name,raw,ai,output,chunk_metres,physics_only,*native=task
    output=Path(output)
    pack=source.parse_pack(raw)
    course=make_course(name,pack['rnw4'],chunk_metres,source.parse_ad(ai))
    if native and native[0]:
        export_driver_data(Path(native[0]),name,raw,ai,pack['by_slot'])
    if not physics_only:
        import gt4_track_mesh
        geometry=output/'geometry'/name/(name+'.gltf')
        geometry_report=gt4_track_mesh.export(raw,geometry)
        course['objects']=[dict(mesh='../geometry/'+name+'/'+name+'.gltf',position=[0,0,0],courseGeometry=True)]
        (geometry.parent/'EXPORT.json').write_text(json.dumps(geometry_report,indent=2))
    (output/'tracks'/('gt4_'+name+'.json')).write_text(json.dumps(course,separators=(',',':')))
    return dict(course=course['course'],sourceSha256=hashlib.sha256(raw).hexdigest(),sourceAiSha256=hashlib.sha256(ai).hexdigest(),chunks=len(course['chunks']),triangles=sum(len(c['road']['polygons']) for c in course['chunks']),maxVertices=max(len(c['road']['vertices'])//3 for c in course['chunks']))


def main():
    p=argparse.ArgumentParser(description=__doc__)
    src=p.add_mutually_exclusive_group(required=True); src.add_argument('--iso',type=Path); src.add_argument('--source-dir',type=Path)
    p.add_argument('--native-output',type=Path,help='New directory for original driving data')
    p.add_argument('--preview-dir',type=Path,help='High-resolution race captures from capture_gt4_track_previews.py')
    p.add_argument('--physics-only',action='store_true',help='Diagnostic collision-only export')
    p.add_argument('--all',action='store_true',help='Export every closed race course in the supported disc catalog'); p.add_argument('--tracks',nargs='+',default=['tsukuba']); p.add_argument('--output',type=Path,required=True); p.add_argument('--chunk-metres',type=float,default=12)
    p.add_argument('--workers',type=int,default=4,help='Parallel course conversions (1..8)')
    args=p.parse_args()
    if not 1<=args.workers<=8:p.error('--workers must be 1..8')
    if args.all:args.tracks=json.loads(Path(__file__).with_name('gt4_course_catalog.json').read_text())['courses']
    if not 2<=args.chunk_metres<=30: p.error('--chunk-metres must be 2..30')
    if len(set(args.tracks))!=len(args.tracks): p.error('Duplicate course identifier')
    if any(not n.isascii() or not n.replace('_','').isalnum() for n in args.tracks): p.error('Invalid course identifier')
    if args.output.exists(): p.error('Output must be a new directory')
    names=args.tracks+[n+'.ad' for n in args.tracks]
    data=read_iso(args.iso,names) if args.iso else {n:(args.source_dir/n).read_bytes() for n in names}
    final_output=args.output
    args.output=final_output.with_name(final_output.name+'.preparing')
    if args.output.exists(): p.error('Staging directory already exists; choose a new output')
    (args.output/'tracks').mkdir(parents=True)
    (args.output/'empty.trp').write_bytes(struct.pack('<I',0))
    if args.native_output:
        args.native_output.mkdir()
        for folder in ('surfaces','environments','vol/crs'):
            (args.native_output/folder).mkdir(parents=True)
    tasks=[(name,data[name],data[name+'.ad'],str(args.output),args.chunk_metres,args.physics_only,args.native_output) for name in args.tracks]
    report=[]
    if args.workers==1:
        for task in tasks:
            report.append(export_course(task))
            print('Course exported:',task[0],len(report),'/',len(tasks),flush=True)
    else:
        from concurrent.futures import ProcessPoolExecutor
        with ProcessPoolExecutor(max_workers=args.workers) as pool:
            for task,row in zip(tasks,pool.map(export_course,tasks)):
                report.append(row)
                print('Course exported:',task[0],len(report),'/',len(tasks),flush=True)
    if not args.physics_only:
        from build_gt4_track_menu import build_ui,base
        ui_names=['projects/arcade/US/CourseRoot.gpb']+['piece/crs_pict/'+n+'.img' for n in sorted(set(args.tracks+[base(n) for n in args.tracks]+[base(n).split('_')[0] for n in args.tracks]))]
        if args.iso:
            ui_files=read_iso(args.iso,ui_names,rooted=True,optional=True)
            build_ui(args.output,lambda name:ui_files.get(name),args.preview_dir)
        else:
            def load_ui(name):
                path=args.source_dir.parent/name
                return path.read_bytes() if path.exists() else None
            build_ui(args.output,load_ui,args.preview_dir)
    (args.output/'IMPORT.json').write_text(json.dumps(dict(status='development-physics' if args.physics_only else 'development-playable',tracks=report,entryCounts={n:json.loads(Path(__file__).with_name('gt4_course_catalog.json').read_text())['entryCounts'].get(n,6) for n in args.tracks}),indent=2))
    args.output.rename(final_output)
    print(json.dumps(report,indent=2))

if __name__=='__main__': main()
