import subprocess, sys, json, os
from playwright.sync_api import sync_playwright
dev=subprocess.Popen([os.environ.get('W8_FLASHTEST','../reson8-files/w8_flashtest'),'--device'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
def talk(h):
    dev.stdin.write(h+'\n'); dev.stdin.flush(); return dev.stdout.readline().strip()
INIT='''
navigator.requestMIDIAccess=async()=>{const inp={name:"KittenRack",onmidimessage:null};const out={name:"KittenRack",state:"connected",send:b=>{const h=Array.from(b,x=>x.toString(16).padStart(2,"0")).join("");window.__dev(h).then(r=>{if(r)inp.onmidimessage&&inp.onmidimessage({data:Uint8Array.from(r.match(/../g).map(x=>parseInt(x,16)))});});}};
return {inputs:new Map([["i",inp]]),outputs:new Map([["o",out]]),onstatechange:null};};
'''
path=sys.argv[1]
with sync_playwright() as p:
    b=p.chromium.launch(args=['--no-sandbox'])
    pg=b.new_page(viewport={'width':1360,'height':900},accept_downloads=True)
    pg.expose_function('__dev',talk); pg.add_init_script(INIT)
    pg.goto('file://'+path); pg.screenshot(path='/tmp/ct/a0.png')
    pg.click('#connect'); pg.wait_for_function('document.getElementById("msg").textContent.startsWith("READ:")',timeout=60000)
    pg.click('#projs .slot:nth-child(5)'); pg.click('#patches .slot:nth-child(4)'); pg.click('#patches .slot:nth-child(7)')
    pg.screenshot(path='/tmp/ct/a1.png',full_page=True)
    with pg.expect_download() as d: pg.click('#everything')
    f=d.value.path(); print('download', d.value.suggested_filename)
    pg.set_input_files('#open',files=[{'name':'RESON8 everything.reson8','mimeType':'application/json','buffer':open(f,'rb').read()}])
    pg.select_option('#place','free'); pg.select_option('select[data-to="0"]','20')
    pg.screenshot(path='/tmp/ct/a2.png',full_page=True)
    pg.on('dialog',lambda d:d.accept())
    pg.click('#send'); pg.wait_for_function('document.getElementById("msg").textContent.startsWith("SENT")',timeout=60000)
    print(pg.inner_text('#msg'), '|', pg.inner_text('#pcount'), '|', pg.inner_text('#tcount'))
    pg.screenshot(path='/tmp/ct/a3.png',full_page=True)
    b.close()
