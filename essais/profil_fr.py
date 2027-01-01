# profil_fr.py iso : ajoute le profil FR à tools/win98_isos.json (mêmes fichiers que les autres profils)
import sys, json, hashlib, copy
from pathlib import Path
R=Path(__file__).resolve().parents[1]/'neo98'; sys.path.insert(0,str(R/'tools'))
import win98_iso as w
iso=Path(sys.argv[1]); m=json.loads(w.MANIFEST.read_text()); P=m['content_profiles']
for p in P: print({k:v for k,v in p.items() if k!='files'}, len(p['files']))
P=[p for p in P if p['language']!='FR']
de=next(p for p in P if p['language']=='DE')
got=w._content_files(iso,w.setup_files(iso),sorted(de['files']))
print('metadonnees', w._metadata(w._content_files(iso,w.setup_files(iso),['SETUPPP.INF'])['SETUPPP.INF']))
new=copy.deepcopy(de)
new.update(id=de['id'].replace('de','fr').replace('german','french'),name=de['name'].replace('German','French'),language='FR')
new.pop("media_evidence",None)
new['files']={n:{**de['files'][n],'size':len(d),'sha256':hashlib.sha256(d).hexdigest()} for n,d in got.items()}
for n in sorted(new['files']):
    same=[p['language'] for p in P if p['files'].get(n,{}).get('sha256')==new['files'][n]['sha256']]
    tous=len({p['files'][n]['sha256'] for p in P if n in p['files']})==1
    print(f'{n:14} identique a {same or "aucun"}', '' if same or not tous else '<-- les autres langues sont toutes identiques')
m['content_profiles']=P+[new]; w.MANIFEST.write_text(json.dumps(m,indent=2,ensure_ascii=False)+'\n'); print(new['id'],new['name'])
