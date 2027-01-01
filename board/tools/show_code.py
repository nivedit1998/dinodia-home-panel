"""Shows a test build's pairing code on the Mac, for a phone that cannot read it from the wall screen: python show_code.py PORT
Each code works once and for five minutes. The picture is refreshed as the code changes and deleted at the end."""
import atexit, os, shutil, subprocess, sys, tempfile, time
argv, port = sys.argv, sys.argv[1]
sys.argv = [argv[0], port]
here = os.path.dirname(os.path.abspath(__file__))
exec(open(os.path.join(here, "bench.py")).read())
home = tempfile.mkdtemp(prefix="dinodia-code-"); atexit.register(shutil.rmtree, home, True)
def ask(c): s.reset_input_buffer(); s.write(c.encode() + b"\n"); return list(lines("OK", 40))
def look():
    got = ask("shot"); at = [i for i, l in enumerate(got) if l.startswith("SHOT")][0]
    runs = "".join(got[at + 1:got.index("END")]).strip(",").split(",")
    y, x = 110, 512; n = 0                          # just inside the top of the white card
    for r in runs:
        k, v = (int(q, 16) for q in r.split(":")); n += k
        if n > y * 1024 + x: break
    if v not in (0xFFFF, 0xFFFFFF): return False
    png(home + "/new.png", runs, got[at].endswith("3")); os.replace(home + "/new.png", home + "/code.png"); return True
time.sleep(9); ask("tap 512 460")                   # Wi-Fi first, then Set up
open(home + "/index.html", "w").write("""<title>Wall panel code</title><body style="margin:0;background:#fff;display:grid;place-items:center;height:100vh">
<div style="width:520px;height:520px;overflow:hidden;position:relative"><img id=i style="position:absolute;image-rendering:pixelated;width:1357px;left:-419px;top:-127px"></div>
<script>setInterval(()=>i.src='code.png?'+Date.now(),3000);i.src='code.png'</script>""")
shown, gone, end = False, 0, time.time() + 25 * 60
while time.time() < end and gone < 3:
    if look():
        gone = 0
        if not shown: subprocess.run(["open", home + "/index.html"]); shown = True; print("code is on the Mac", flush=True)
    elif shown: gone += 1
    time.sleep(6)
print("finished: the wall screen has left the code page" if gone else "finished: time is up" , flush=True)
