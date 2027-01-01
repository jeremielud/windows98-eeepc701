"""screen.py GESTURE…: act on the console of the virtual machine as a person does (QEMU's keyboard and mouse), and photograph it.
key:a-b  type:names of keys with spaces between  move:DX,DY  drag:X,Y  mouse:X,Y (of SIZE=WxH, 800x600)  click  double  right
wheel:NOTCHES  wait:seconds  photo:file.png"""
import io, json, os, socket, sys, time
from pathlib import Path
D = Path(__file__).resolve().parent
L, H = map(int, os.environ.get('SIZE', '800x600').split('x'))
s = socket.socket(socket.AF_UNIX); s.connect(str(D / 'mon.sock')); s.settimeout(5)
def read():  # until it is silent
    b = b''
    s.settimeout(2)
    try:
        while True:
            b += s.recv(65536); s.settimeout(.03)
    except socket.timeout: return b.decode('latin-1')
def say(c): s.sendall(c.encode() + b'\n'); return read()
q = socket.socket(socket.AF_UNIX); q.connect(str(D / 'qmp.sock')); q = q.makefile('rw')
def qmp(c, **a):
    q.write(json.dumps({'execute': c, 'arguments': a}) + '\n'); q.flush()
    while 'return' not in (r := json.loads(q.readline())) :
        if 'error' in r: sys.exit(r['error'])
q.readline(); qmp('qmp_capabilities')
def go(x, y):  # the USB tablet: absolute
    qmp('input-send-event', events=[{'type': 'abs', 'data': {'axis': a, 'value': v}} for a, v in (('x', x * 32767 // (L - 1)), ('y', y * 32767 // (H - 1)))])
def button(down, which='left'): qmp('input-send-event', events=[{'type': 'btn', 'data': {'button': which, 'down': down}}])
read()
for g in sys.argv[1:]:
    name, _, v = g.partition(':')
    if name == 'key': say('sendkey ' + v); time.sleep(.15)
    elif name == 'type':
        for k in v.split(): say('sendkey ' + k + ' 40'); time.sleep(.09)
    elif name == 'mouse': go(*map(int, v.split(','))); time.sleep(.15)
    elif name == 'move':  # the PS/2 mouse: relative
        x, y = map(int, v.split(','))
        qmp('input-send-event', events=[{'type': 'rel', 'data': {'axis': 'x', 'value': x}}, {'type': 'rel', 'data': {'axis': 'y', 'value': y}}]); time.sleep(.02)
    elif name == 'drag': button(True); time.sleep(.1); go(*map(int, v.split(','))); time.sleep(.2); button(False); time.sleep(.2)
    elif name == 'wheel':
        for _ in range(abs(int(v))): b = 'wheel-down' if int(v) < 0 else 'wheel-up'; button(True, b); button(False, b); time.sleep(.05)
    elif name in ('click', 'double', 'right'):
        for _ in range(2 if name == 'double' else 1): button(True, 'right' if name == 'right' else 'left'); time.sleep(.05); button(False, 'right' if name == 'right' else 'left'); time.sleep(.08)
    elif name == 'wait': time.sleep(float(v))
    elif name == 'photo':
        from PIL import Image
        t = D / 'photo.ppm'; say(f'screendump {t}'); time.sleep(.3); i = Image.open(io.BytesIO(t.read_bytes())); i.save(v); t.unlink(); print(v, i.size)
