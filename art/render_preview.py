"""Renders the pedal at its defaults in headless Chrome with mod-ui's own jQuery, Mustache and base styles.

Usage: python3 art/render_preview.py <mod-ui checkout>   writes art/preview/shot.png
With --off it is bypassed. With --screenshots it also writes the plugin's own screenshot and thumbnail. It does not load the plugin.
"""
import json, math, pathlib, re, subprocess, sys
HERE = pathlib.Path(__file__).resolve().parent
M = pathlib.Path(sys.argv[1]).resolve() / "html"; D = HERE.parent / "resources/modgui"; O = HERE / "preview"; O.mkdir(exist_ok=True)
sheet = (D/"stylesheet.css").read_text()
W, H = (int(re.search(rf"\n    {side}:(\d+)px", sheet)[1]) for side in ("width", "height"))
css = sheet.replace("{{{ns}}}", "").replace("/resources/", D.as_uri()+"/").replace("url(/fonts", "url("+(M/"fonts").as_uri())
knobs = {"Gain": 12 / 24, "Lag": (6 - 1) / (64 - 1), "Gate": (-54 + 90) / (-30 + 90), "Tone": math.log(5000 / 500) / math.log(20000 / 500)}
data = dict(controls=[dict(name=n, symbol=n.lower()) for n in knobs], effect=dict(ports=dict(audio=dict(input=[], output=[]))))
shots = "--screenshots" in sys.argv
page = "transparent" if shots else "#3a3a3a"
html = f"""<!doctype html><meta charset=utf8><link rel=stylesheet href="{(M/'css/main.css').as_uri()}"><link rel=stylesheet href="{(M/'css/pedals.css').as_uri()}"><style>{css}
html,body{{background:{page}!important;margin:0;overflow:hidden}} .slot{{position:absolute;left:40px;top:30px}}</style>
<script src="{(M/'js/lib/jquery-1.9.1.min.js').as_uri()}"></script><script src="{(M/'js/lib/mustache.js').as_uri()}"></script><body><script>
var icon=$('<div class="slot mod-pedal">').html(Mustache.render({json.dumps((D/'icon.html').read_text())},{json.dumps(data)})).appendTo('body')
icon.find('.mod-footswitch').addClass('{'on' if '--off' in sys.argv else 'off'}');
{json.dumps(list(knobs.values()))}.forEach(function(v,i){{icon.find('.mod-knob-image').eq(i).css('background-position',-Math.round(v*49)*100+'px 0')}})
</script>"""
(O/"t.html").write_text(html)
subprocess.run(["/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", "--headless=new", "--disable-gpu", "--allow-file-access-from-files", "--hide-scrollbars", *["--default-background-color=00000000"] * shots, "--force-device-scale-factor=2", f"--user-data-dir={O}/chrome", f"--window-size={W + 80},{H + 160}", f"--screenshot={O}/shot.png", (O/"t.html").as_uri()], timeout=45, capture_output=True)
if shots:
    from PIL import Image
    im = Image.open(O/"shot.png").convert("RGBA").crop((80, 60, 80 + W * 2, 60 + H * 2))
    im.resize((W, H), Image.LANCZOS).save(D/"screenshot.png"); im.resize((round(W * 64 / H), 64), Image.LANCZOS).save(D/"thumbnail.png")
