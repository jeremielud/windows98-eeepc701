# ecran.py geste… : agit sur la console de la VM comme une personne (clavier et souris virtuels de QEMU) et la photographie.
# touche:a-b  taper:qcodes séparés par des espaces  bouger:DX,DY  glisser:X,Y  souris:X,Y (écran 800x600 ou TAILLE=LxH)  clic  double  droit  molette:CRANS  photo:fichier.png  attendre:secondes
import io, json, os, socket, sys, time
from pathlib import Path
D = Path(__file__).resolve().parent
L, H = map(int, os.environ.get('TAILLE', '800x600').split('x'))
s = socket.socket(socket.AF_UNIX); s.connect(str(D / 'mon.sock')); s.settimeout(5)
def lire():  # jusqu'à un silence
    b = b''
    s.settimeout(2)
    try:
        while True:
            b += s.recv(65536); s.settimeout(.03)
    except socket.timeout: return b.decode('latin-1')
def dire(c): s.sendall(c.encode() + b'\n'); return lire()
q = socket.socket(socket.AF_UNIX); q.connect(str(D / 'qmp.sock')); q = q.makefile('rw')
def qmp(c, **a):
    q.write(json.dumps({'execute': c, 'arguments': a}) + '\n'); q.flush()
    while 'return' not in (r := json.loads(q.readline())) :
        if 'error' in r: sys.exit(r['error'])
q.readline(); qmp('qmp_capabilities')
def aller(x, y):  # tablette USB : position absolue
    qmp('input-send-event', events=[{'type': 'abs', 'data': {'axis': a, 'value': v}} for a, v in (('x', x * 32767 // (L - 1)), ('y', y * 32767 // (H - 1)))])
def bouton(bas, lequel='left'): qmp('input-send-event', events=[{'type': 'btn', 'data': {'button': lequel, 'down': bas}}])
lire()
for g in sys.argv[1:]:
    nom, _, v = g.partition(':')
    if nom == 'touche': dire('sendkey ' + v); time.sleep(.15)
    elif nom == 'taper':
        for k in v.split(): dire('sendkey ' + k + ' 40'); time.sleep(.09)
    elif nom == 'souris': aller(*map(int, v.split(','))); time.sleep(.15)
    elif nom == 'bouger':  # souris PS/2 : déplacement relatif
        x, y = map(int, v.split(','))
        qmp('input-send-event', events=[{'type': 'rel', 'data': {'axis': 'x', 'value': x}}, {'type': 'rel', 'data': {'axis': 'y', 'value': y}}]); time.sleep(.02)
    elif nom == 'glisser': bouton(True); time.sleep(.1); aller(*map(int, v.split(','))); time.sleep(.2); bouton(False); time.sleep(.2)
    elif nom == 'molette':
        for _ in range(abs(int(v))): b = 'wheel-down' if int(v) < 0 else 'wheel-up'; bouton(True, b); bouton(False, b); time.sleep(.05)
    elif nom in ('clic', 'double', 'droit'):
        for _ in range(2 if nom == 'double' else 1): bouton(True, 'right' if nom == 'droit' else 'left'); time.sleep(.05); bouton(False, 'right' if nom == 'droit' else 'left'); time.sleep(.08)
    elif nom == 'attendre': time.sleep(float(v))
    elif nom == 'photo':
        from PIL import Image
        t = D / 'photo.ppm'; dire(f'screendump {t}'); time.sleep(.3); i = Image.open(io.BytesIO(t.read_bytes())); i.save(v); t.unlink(); print(v, i.size)
