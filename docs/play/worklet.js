// SPDX-License-Identifier: GPL-3.0-only
// RESON8 in the browser: the audio worklet. The firmware (reson8.wasm) runs here, on the audio thread, as on the FM-1:
// 128 frames a block at 44.1 kHz, the panel between blocks. The page sends the controls; this sends back the screen,
// the lights and, when it changed, the flash.
class Reson8 extends AudioWorkletProcessor {
  constructor(opt) {
    super();
    const o = opt.processorOptions;
    this.x = new WebAssembly.Instance(o.module, {}).exports;
    this.mem = () => this.x.memory.buffer;
    const STORE = 0x97000, END = 0xE0000;
    this.store = [STORE, END];
    if (o.flash && o.flash.byteLength === END - STORE) {
      const f = new Uint8Array(this.mem(), this.x.w8w_flash(), 0x100000);
      f.fill(0xFF);
      f.set(new Uint8Array(o.flash), STORE);
      this.x.w8w_boot(0);
    } else this.x.w8w_boot(1);
    this.gen = this.x.w8w_flash_gen();
    this.genAt = 0;
    this.blocks = 0;
    this.port.onmessage = (e) => this.take(e.data);
    this.port.postMessage({ t: 'ready', version: this.str(this.x.w8w_version()) });
  }
  str(p) { const m = new Uint8Array(this.mem()); let s = ''; while (m[p]) s += String.fromCharCode(m[p++]); return s; }
  take(d) {
    const x = this.x;
    if (d.t === 'b') x.w8w_button(d.id, d.down ? 1 : 0);
    else if (d.t === 'e') x.w8w_enc(d.k, d.d);
    else if (d.t === 'k') x.w8w_key(d.k, d.down ? 1 : 0);
    else if (d.t === 'm') x.w8w_master(d.q12);
    else if (d.t === 'midi') {
      const b = d.data;
      if (b[0] === 0xF0) {
        const buf = new Uint8Array(this.mem(), x.w8w_sysex_buf(), 1100);
        if (b.length > buf.length) return;
        buf.set(b);
        const n = x.w8w_sysex(x.w8w_sysex_buf(), b.length);
        if (n) this.port.postMessage({ t: 'sysex', data: new Uint8Array(this.mem(), x.w8w_sysex_out(), n).slice() });
      } else if (b.length >= 1) x.w8w_midi(b[0], b[1] || 0, b[2] || 0);
    }
  }
  process(_in, out) {
    const x = this.x, l = out[0][0], r = out[0][1] || out[0][0];
    x.w8w_block();
    const o = new Float32Array(this.mem(), x.w8w_out(), 256);
    l.set(o.subarray(0, 128));
    r.set(o.subarray(128, 256));
    if (x.w8w_ui()) {
      const fb = new Uint8Array(this.mem(), x.w8w_fb(), 240 * 240 * 2).slice();
      this.port.postMessage({ t: 'fb', fb, leds: [x.w8w_leds(0), x.w8w_leds(1), x.w8w_leds(2), x.w8w_leds(3)] }, [fb.buffer]);
    }
    this.blocks++;
    const g = x.w8w_flash_gen();
    if (g !== this.gen) { this.gen = g; this.genAt = this.blocks; this.dirty = true; }
    if (this.dirty && this.blocks - this.genAt > 340) {       // a second after the last write: the page keeps it
      this.dirty = false;
      const f = new Uint8Array(this.mem(), x.w8w_flash() + this.store[0], this.store[1] - this.store[0]).slice();
      this.port.postMessage({ t: 'flash', flash: f }, [f.buffer]);
    }
    return true;
  }
}
registerProcessor('reson8', Reson8);
