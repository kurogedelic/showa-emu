// HARB1 famicart host: plays the Pi's part for a HARB1 cartridge (core: MapperHarb).
// drovius.wasm is the game (kurogedelic/HARB1, pi/harb-copter, desert/web.rs), built with
// Asyncify: each game step ends in env.js_end_frame, where it unwinds back to us; the next
// step rewinds into it. Between steps we carry its packets to the cart (frame, sprite page,
// mailbox) and the cart's pad report to it, as SWD does on the hardware.
'use strict';

async function createHarbHost(source) {
  const bytes = source instanceof ArrayBuffer || ArrayBuffer.isView(source)
    ? source
    : await (await fetch(source)).arrayBuffer();
  let ex = null;
  let data = 0, dataSize = 0;
  let state = 'idle';        // idle | unwinding | rewinding
  let started = false, ended = false;
  const u32 = () => new Uint32Array(ex.memory.buffer);
  const imports = {
    env: {
      js_end_frame() {
        if (state === 'rewinding') {          // back where we left off: carry on
          ex.asyncify_stop_rewind();
          state = 'idle';
          return;
        }
        const m = u32();                      // save the stack from the start of the area
        m[data >> 2] = data + 8;
        m[(data >> 2) + 1] = data + dataSize;
        ex.asyncify_start_unwind(data);
        state = 'unwinding';
      },
      js_log(p, n) {
        console.warn(new TextDecoder().decode(new Uint8Array(ex.memory.buffer, p, n)));
      },
    },
  };
  const { instance } = await WebAssembly.instantiate(bytes, imports);
  ex = instance.exports;
  data = ex.drovius_async_data();
  dataSize = ex.drovius_async_size();
  ex.drovius_init();

  return {
    get ended() { return ended; },
    // One game step with these pads (pad 1 | pad 2 << 8, report bit order).
    // Returns which packets it sent: bit 0 frame, 1 sprite page, 2 mailbox, 3 spans.
    step(pads) {
      if (ended) return 0;
      ex.drovius_set_pads(pads);
      if (!started) {
        started = true;
        ex.drovius_run();
      } else {
        state = 'rewinding';                  // (it reads the saved stack back from where unwinding left off)
        ex.asyncify_start_rewind(data);
        ex.drovius_run();
      }
      if (state === 'unwinding') {
        ex.asyncify_stop_unwind();
        state = 'idle';
      } else {
        ended = true;                         // run() returned: the game is over for good
      }
      return ex.drovius_dirty();
    },
    frame() { return new Uint8Array(ex.memory.buffer, ex.drovius_frame(), 15360); },
    sprites() { return new Uint8Array(ex.memory.buffer, ex.drovius_sprites(), 4096); },
    mailbox() { return new Uint8Array(ex.memory.buffer, ex.drovius_mailbox(), 384); },
    // palette per 8x1 span (32 x 240), sent while 8x1 attributes are on
    spans() { return new Uint8Array(ex.memory.buffer, ex.drovius_spans(), 32 * 240); },
    // 8x1 attributes (a next-board idea): the game picks a palette per 8x1 span, the cart
    // answers the attribute fetches (core: MapperHarb::ntRead)
    setSpan8(on) { ex.drovius_set_span8(on ? 1 : 0); },
    // n samples (32 kHz mono, n <= 4096) of the game's sound
    audio(n) { return new Float32Array(ex.memory.buffer, ex.drovius_audio(n), n); },
  };
}

// Drives a host against the emulator core (api: the nes_* / harb_* exports, heap: HEAPU8).
// Call after each burst of emulation: one game step per new pad report (an NMI of the cart's
// display program), as the Pi does.
function createHarbLink(host, api, Module) {
  let lastSeq = -1;
  const AUDIO_TARGET = 1600;   // samples queued in the cart (50 ms at 32 kHz)
  function put(bytes, type) {
    Module.HEAPU8.set(bytes, api.harbBuffer());
    api.harbStage(type);
  }
  let span8 = false;
  return {
    get span8() { return span8; },
    setSpan8(on) { span8 = !!on; host.setSpan8(span8); },
    pump() {
      if (!api.harbPresent() || host.ended) return 0;
      const seq = api.harbReportSeq();
      if (lastSeq < 0) lastSeq = seq - 1;
      let steps = Math.min((seq - lastSeq) >>> 0, 4);   // a slow tab: catch up a little, then let it go
      lastSeq = seq;
      if (seq === 0) steps = 0;
      const rp = api.harbReport();
      const pads = Module.HEAPU8[rp + 1] | (Module.HEAPU8[rp + 2] << 8);
      for (let i = 0; i < steps; i++) {
        const dirty = host.step(pads);
        if (dirty & 1) put(host.frame(), 1);
        if (dirty & 2) put(host.sprites(), 2);
        if (dirty & 4) put(host.mailbox(), 4);
        if (dirty & 8) put(host.spans(), 8);
        api.harbCommit();                     // one step's packets show together
      }
      // the cart's DAC: keep it topped up to AUDIO_TARGET
      api.harbTakeConsumed();
      const n = Math.max(0, Math.min(4096, AUDIO_TARGET - api.harbAudioQueued()));
      if (n > 0) {
        const s = host.audio(n);
        new Float32Array(Module.HEAPU8.buffer, api.harbBuffer(), n).set(s);
        api.harbPushAudio(n);
      }
      return steps;
    },
  };
}

if (typeof module !== 'undefined') module.exports = { createHarbHost, createHarbLink };
