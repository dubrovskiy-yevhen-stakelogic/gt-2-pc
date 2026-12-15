"""Build native arcade catalog pages from owned GT4 pictures and imported road data."""
import argparse,json,io,math
from pathlib import Path
from PIL import Image,ImageDraw,ImageFont,ImageOps
import gt4_tex1,gt4_gpb
NAMES={'akasaka':'Tokyo R246','apricot':'Apricot Hill Raceway','assisi':'Citta di Aria','autumn':'Autumn Ring','capri':'Costa di Amalfi','deepforest':'Deep Forest Raceway','fisco':'Fuji Speedway 90s','fisco_old':'Fuji Speedway 80s','grandcanyon':'Grand Canyon','grandvalley':'Grand Valley Speedway','grandvalley_east':'Grand Valley East','highspeedring':'High Speed Ring','hongkong':'Hong Kong','icerace':'Chamonix','infineon':'Infineon Raceway','infineon_nascar':'Infineon Stock Car Course','kashiwa':'Motorland','laguna':'Laguna Seca Raceway','midfield':'Mid-Field Raceway','mini':'Autumn Ring Mini','montecarlo':"Cote d'Azur",'motegi':'Twin Ring Motegi','motegi_east':'Motegi East Course','motegi_west':'Motegi West Course','newyork':'New York','new_fisco':'Fuji Speedway 2005','new_fisco_gt':'Fuji Speedway GT','nurburgring':'Nurburgring Nordschleife','nursnow':'Ice Arena','oval':'Super Speedway','paris_rally':'George V Paris','paris_tarmac':'Circuit de Paris','route5':'Special Stage Route 5','route5_club':'Clubman Stage Route 5','sarthe':'Circuit de la Sarthe','sarthe24':'Circuit de la Sarthe 24H','sarthe_old':'La Sarthe - No Chicanes','sarthe_old24':'La Sarthe 24H - No Chicanes','seattle':'Seattle Circuit','seoul':'Seoul Central','smtsouth':'Swiss Alps','suzuka':'Suzuka Circuit','suzuka_east':'Suzuka East Course','suzuka_west':'Suzuka West Course','tahiti_maze':'Tahiti Maze','testcourse':'Test Course','trialmt':'Trial Mountain Circuit','tsukuba':'Tsukuba Circuit','yosemite':'El Capitan','yosemite_dirt':'Cathedral Rocks Trail I','yosemite_dirt_short':'Cathedral Rocks Trail II'}
REAL={'fisco','fisco_old','new_fisco','new_fisco_gt','infineon','infineon_nascar','laguna','motegi','motegi_east','motegi_west','nurburgring','oval','sarthe','sarthe24','sarthe_old','sarthe_old24','suzuka','suzuka_east','suzuka_west','tsukuba'}
CITY={'akasaka','assisi','capri','hongkong','newyork','montecarlo','paris_rally','paris_tarmac','seattle','seoul'}
DIRT={'grandcanyon','icerace','nursnow','smtsouth','tahiti_maze','yosemite_dirt','yosemite_dirt_short'}
CATS=['WORLD CIRCUITS','ORIGINAL CIRCUITS','CITY COURSES','DIRT & SNOW']
def base(n):return n.removeprefix('r_').removesuffix('_wet').removesuffix('24')
def font(n,bold=False):
 path=Path('C:/Windows/Fonts/'+('arialbd.ttf' if bold else 'arial.ttf'))
 return ImageFont.truetype(str(path) if path.exists() else ('DejaVuSans-Bold.ttf' if bold else 'DejaVuSans.ttf'),n)
def decode(raw):
 t=gt4_tex1.Tex1(raw);w,h,px=gt4_tex1.decode_texture(t.build_gs(),t.variant_tex0(0,0));im=Image.open(io.BytesIO(gt4_tex1.png_bytes(w,h,px))).convert('RGBA');c=gt4_tex1.clamp_fields(t.textures[0]['clamp'])
 if c['wms']==2 and c['wmt']==2:im=im.crop((0,0,min(w,c['maxu']+1),min(h,c['maxv']+1)))
 return im

def build_ui(pack,load_image,preview_dir=None,refresh_grids=False):
 raw_pack=load_image('projects/arcade/US/CourseRoot.gpb');embedded={}
 if raw_pack:
  embedded={e[0]:gt4_gpb.entry_data(raw_pack,e)[0] for e in gt4_gpb.parse(raw_pack)[1]}
 pack=Path(pack);out=pack/'menu';out.mkdir(exist_ok=True);catalog=json.loads(Path(__file__).with_name('gt4_course_catalog.json').read_text());groups={};rows=[];images={}
 for n in catalog['courses']:
  p=pack/'tracks'/('gt4_'+n+'.json')
  if not p.exists():continue
  b=base(n);category=3 if b in DIRT else 2 if b in CITY else 0 if b in REAL else 1
  row=dict(id=n,group=b,name=NAMES.get(b,b.replace('_',' ').title()),category=category,cars=catalog['entryCounts'][n],variant='24H TRACK' if n.endswith('24') else 'WET' if n.endswith('_wet') else 'REVERSE' if n.startswith('r_') else 'NORMAL')
  d=json.loads(p.read_text());row['length']=round(d['courseLength']);row['points']=[(c['origin'][0],c['origin'][2]) for c in d['chunks']];row['surface']='SNOW' if b in {'nursnow','icerace'} else 'GRAVEL' if category==3 else 'WET TARMAC' if n.endswith('_wet') else 'TARMAC';groups.setdefault(b,[]).append(row);rows.append(row)
  if b not in images:
   if refresh_grids:
    preview=out/(b+'-preview.png')
    images[b]=Image.open(preview).convert('RGB') if preview.is_file() else None
    continue
   image=None
   for candidate in [n,b,b.split('_')[0]]:
    raw=load_image('piece/crs_pict/'+candidate+'.img') or embedded.get('image/piece/crs_mini/'+candidate+'.png')
    if raw:
     image=decode(raw);break
   capture=(Path(preview_dir) if preview_dir else out/'previews')/(b+'.png')
   if capture.is_file():
    with Image.open(capture) as shot:
     if shot.width<1156 or shot.height<648:raise ValueError('Preview capture too small: '+str(capture))
     image=shot.convert('RGB').copy()
    dest=out/'previews'/(b+'.png');dest.parent.mkdir(exist_ok=True)
    if capture.resolve()!=dest.resolve():image.save(dest)
   images[b]=image
   logo=embedded.get('image/piece/crs_logo/'+b+'.png')
   if logo:decode(logo).save(out/(b+'-logo.png'))
 # Persist original decoded pictures separately, useful to future live layouts.
 for b,im in images.items():
  if im and not refresh_grids:im.save(out/(b+'-preview.png'))
 for row in rows:
  if refresh_grids and row["cars"]!=2:continue
  group=groups[row['group']];peers=[g[0] for g in groups.values() if g[0]['category']==row['category']];index=next(i for i,x in enumerate(peers) if x['group']==row['group'])
  for mode in ['race','race8','race12','race16','time']:
   im=Image.new('RGB',(1280,720),(22,27,31));dr=ImageDraw.Draw(im)
   # GT4-like silver header, disciplined panels and amber focus.
   for y in range(84):dr.line((0,y,1280,y),fill=(232-y//3,235-y//3,236-y//3))
   dr.text((34,13),'GRAN TURISMO',font=font(20,True),fill='#323b42');dr.text((249,2),'4',font=font(65,True),fill='#293842');dr.text((326,20),'ARCADE / COURSE SELECTION',font=font(27,True),fill='#35424b');dr.text((1133,23),'GT4',font=font(33,True),fill='#9b661f')
   for j,label in enumerate(CATS):
    x=30+j*310;sel=j==row['category'];dr.rectangle((x,103,x+295,144),fill='#ad732c' if sel else '#333f47');dr.text((x+14,113),label,font=font(19,True),fill='white' if sel else '#b8c4cb')
   # Left course list; preserve neighboring courses rather than repeating variants.
   start=max(0,min(index-2,len(peers)-7))
   for j,item in enumerate(peers[start:start+7]):
    y=167+j*58;sel=item['group']==row['group'];dr.rectangle((30,y,331,y+51),fill='#9a682d' if sel else '#2d363d');dr.text((43,y+8),f'{start+j+1:02d}',font=font(13),fill='#e7c58d' if sel else '#8f9da6')
    name=item['name'];f=font(17,sel)
    while dr.textbbox((0,0),name,font=f)[2]>245:f=font(f.size-1,sel)
    dr.text((73,y+15),name,font=f,fill='white' if sel else '#bac4ca')
   dr.text((32,591),f'{index+1:02d} / {len(peers):02d} COURSES',font=font(16),fill='#a8b7c1')
   pic=images[row['group']]
   if pic:
    hero=ImageOps.fit(pic.convert('RGB'),(578,324),method=Image.Resampling.LANCZOS);im.paste(hero,(355,166));dr=ImageDraw.Draw(im)
   else:
    dr.rectangle((355,166,933,490),fill='#34424b');dr.text((402,297),'CIRCUIT OVERVIEW',font=font(28,True),fill='#b9c7cf')
   logo_path=out/(row['group']+'-logo.png')
   if logo_path.exists():
    logo=Image.open(logo_path).convert('RGBA');logo.thumbnail((180,64),Image.Resampling.LANCZOS);im.paste(logo,(739,181),logo)
   dr.rectangle((355,444,933,490),fill='#202b32');title=font(25,True)
   while dr.textbbox((0,0),row['name'],font=title)[2]>550:title=font(title.size-1,True)
   dr.text((369,451),row['name'],font=title,fill='white')
   # Route outline from the actual imported RNW4 data.
   dr.rectangle((950,166,1250,490),fill='#182127');dr.text((972,184),'CIRCUIT MAP',font=font(16,True),fill='#9dacb7')
   pts=row['points'];xs=[p[0] for p in pts];ys=[p[1] for p in pts];scale=min(244/(max(xs)-min(xs) or 1),230/(max(ys)-min(ys) or 1));cx=(max(xs)+min(xs))/2;cy=(max(ys)+min(ys))/2;xy=[(1100+(x-cx)*scale,350+(z-cy)*scale) for x,z in pts];dr.line(xy+[xy[0]],fill='#e0e7eb',width=3);x,y=xy[0];dr.ellipse((x-5,y-5,x+5,y+5),fill='#f6b54c')
   for x,label,value in [(355,'TOTAL LENGTH',f"{row['length']/1000:.3f} km"),(660,'SURFACE',row['surface']),(974,'GRID',str(1 if mode=='time' else 6 if mode=='race' else int(mode[4:]))+' CAR'+('' if mode=='time' else 'S'))]:
    dr.text((x,510),label,font=font(14,True),fill='#9cabb5');dr.text((x,532),value,font=font(25,True),fill='#f3f4f5')
   desc=('A snow course with limited grip and close barriers.' if row['surface']=='SNOW' else 'A loose-surface course. Balance traction and corner entry.' if row['category']==3 else 'A street circuit: precise braking and clean lines matter.' if row['category']==2 else 'An original Gran Turismo circuit with its own rhythm.' if row['category']==1 else 'A real-world venue recreated in Gran Turismo 4.')
   dr.text((355,578),desc,font=font(17),fill='#b8c4cb')
   x=355
   for variant in group:
    selected=variant['id']==row['id'];dr.rectangle((x,611,x+125,646),fill='#aa742e' if selected else '#38434b');dr.text((x+13,619),variant['variant'],font=font(16,True),fill='white');x+=138
   dr.rectangle((950,611,1250,646),fill='#34434c');dr.text((968,619),'SINGLE RACE' if mode.startswith('race') else 'TIME ATTACK',font=font(17,True),fill='#f0c581')
   dr.rectangle((0,670,1280,720),fill='#10181d');dr.text((30,685),'UP/DOWN  Course     LEFT/RIGHT  Variant     L1/R1  Category',font=font(16),fill='#b2c0c8');dr.text((757,685),'R2 Grid   SELECT Mode   X Race   O GT2',font=font(16,True),fill='#efc982')
   im.save(out/(row['id']+'-'+mode+'.png'))
 if refresh_grids:return
 payload=dict(version=1,groups=[dict(id=b,category=g[0]['category'],name=g[0]['name'],variants=[{k:v for k,v in x.items() if k!='points'} for x in g]) for b,g in groups.items()])
 (out/'catalog.json').write_text(json.dumps(payload,indent=2));print('GT4 arcade UI:',len(groups),'courses,',len(rows),'variants',flush=True)
 return payload
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('--pack',type=Path,required=True);src=p.add_mutually_exclusive_group(required=True);src.add_argument('--source-dir',type=Path);src.add_argument('--refresh-grids','--refresh-city-grids',action='store_true');p.add_argument('--preview-dir',type=Path);a=p.parse_args()
 def load(name):
  if a.refresh_grids:return None
  p=a.source_dir/name;return p.read_bytes() if p.exists() else None
 build_ui(a.pack,load,a.preview_dir,a.refresh_grids)
