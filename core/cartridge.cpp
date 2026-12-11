#include "nes.h"

namespace nes {

// ------------------------------------------------------------- Mapper 0: NROM
class Mapper0 : public Mapper {
public:
    using Mapper::Mapper;
    uint8_t cpuRead(uint16_t addr) override {
        if (addr >= 0x8000) return prg_[(addr - 0x8000) % prg_.size()];
        if (addr >= 0x6000) return prgRam_[addr - 0x6000];
        return 0;
    }
    void cpuWrite(uint16_t addr, uint8_t v) override {
        if (addr >= 0x6000 && addr < 0x8000) prgRam_[addr - 0x6000] = v;
    }
    uint8_t ppuRead(uint16_t addr) override { return chr_[addr & 0x1FFF]; }
};

// ------------------------------------------------------------- Mapper 1: MMC1
class Mapper1 : public Mapper {
public:
    Mapper1(std::vector<uint8_t> prg, std::vector<uint8_t> chr, Mirroring m, bool battery)
        : Mapper(std::move(prg), std::move(chr), m, battery) {
        prgBanks_ = (int)(prg_.size() / 0x4000);
    }
    uint8_t cpuRead(uint16_t addr) override {
        if (addr >= 0x6000 && addr < 0x8000) return prgRam_[addr - 0x6000];
        if (addr < 0x8000) return 0;
        int bank;
        int prgMode = (control_ >> 2) & 3;
        if (prgMode <= 1) {
            bank = (prgBank_ & 0x0E) + ((addr >> 14) & 1);   // 32KB mode
        } else if (prgMode == 2) {
            bank = (addr < 0xC000) ? 0 : prgBank_;
        } else {
            bank = (addr < 0xC000) ? prgBank_ : prgBanks_ - 1;
        }
        return prg_[((bank % prgBanks_) * 0x4000) + (addr & 0x3FFF)];
    }
    void cpuWrite(uint16_t addr, uint8_t v) override {
        if (addr >= 0x6000 && addr < 0x8000) { prgRam_[addr - 0x6000] = v; return; }
        if (addr < 0x8000) return;
        if (v & 0x80) {
            shift_ = 0x10;
            control_ |= 0x0C;
            return;
        }
        bool full = shift_ & 1;
        shift_ = (shift_ >> 1) | ((v & 1) << 4);
        if (!full) return;
        uint8_t d = shift_;
        shift_ = 0x10;
        switch ((addr >> 13) & 3) {
        case 0:
            control_ = d;
            switch (d & 3) {
            case 0: mirroring_ = Mirroring::SingleLow; break;
            case 1: mirroring_ = Mirroring::SingleHigh; break;
            case 2: mirroring_ = Mirroring::Vertical; break;
            case 3: mirroring_ = Mirroring::Horizontal; break;
            }
            break;
        case 1: chrBank0_ = d; break;
        case 2: chrBank1_ = d; break;
        case 3: prgBank_ = d & 0x0F; break;
        }
    }
    uint8_t ppuRead(uint16_t addr) override { return chr_[chrAddr(addr)]; }
    void ppuWrite(uint16_t addr, uint8_t v) override { if (chrRam_) chr_[chrAddr(addr)] = v; }
private:
    size_t chrAddr(uint16_t addr) {
        size_t banks4k = chr_.size() / 0x1000;
        size_t a;
        if (control_ & 0x10) {
            int bank = (addr < 0x1000) ? chrBank0_ : chrBank1_;
            a = (bank % banks4k) * 0x1000 + (addr & 0x0FFF);
        } else {
            a = ((chrBank0_ & 0x1E) % banks4k) * 0x1000 + (addr & 0x1FFF);
        }
        return a % chr_.size();
    }
    uint8_t shift_ = 0x10;
    uint8_t control_ = 0x0C;
    uint8_t chrBank0_ = 0, chrBank1_ = 0, prgBank_ = 0;
    int prgBanks_;
};

// ------------------------------------------------------------ Mapper 2: UxROM
class Mapper2 : public Mapper {
public:
    Mapper2(std::vector<uint8_t> prg, std::vector<uint8_t> chr, Mirroring m, bool battery)
        : Mapper(std::move(prg), std::move(chr), m, battery) {
        prgBanks_ = (int)(prg_.size() / 0x4000);
    }
    uint8_t cpuRead(uint16_t addr) override {
        if (addr < 0x8000) {
            if (addr >= 0x6000) return prgRam_[addr - 0x6000];
            return 0;
        }
        int bank = (addr < 0xC000) ? bank_ : prgBanks_ - 1;
        return prg_[(bank % prgBanks_) * 0x4000 + (addr & 0x3FFF)];
    }
    void cpuWrite(uint16_t addr, uint8_t v) override {
        if (addr >= 0x8000) bank_ = v;
        else if (addr >= 0x6000) prgRam_[addr - 0x6000] = v;
    }
    uint8_t ppuRead(uint16_t addr) override { return chr_[addr & 0x1FFF]; }
private:
    int bank_ = 0, prgBanks_;
};

// ------------------------------------------------------------ Mapper 3: CNROM
class Mapper3 : public Mapper {
public:
    using Mapper::Mapper;
    uint8_t cpuRead(uint16_t addr) override {
        if (addr >= 0x8000) return prg_[(addr - 0x8000) % prg_.size()];
        return 0;
    }
    void cpuWrite(uint16_t addr, uint8_t v) override {
        // no mask: oversize CNROM (e.g. Convoy no Nazo, 64KB CHR) uses more than 2 bits
        if (addr >= 0x8000) bank_ = v % (int)(chr_.size() / 0x2000);
    }
    uint8_t ppuRead(uint16_t addr) override {
        return chr_[(size_t)bank_ * 0x2000 + (addr & 0x1FFF)];
    }
private:
    int bank_ = 0;
};

// ------------------------------------------------------------- Mapper 4: MMC3
class Mapper4 : public Mapper {
public:
    Mapper4(std::vector<uint8_t> prg, std::vector<uint8_t> chr, Mirroring m, bool battery)
        : Mapper(std::move(prg), std::move(chr), m, battery) {
        prgBanks8k_ = (int)(prg_.size() / 0x2000);
        fourScreen_ = (m == Mirroring::FourScreen);
    }
    uint8_t cpuRead(uint16_t addr) override {
        if (addr >= 0x6000 && addr < 0x8000) return prgRam_[addr - 0x6000];
        if (addr < 0x8000) return 0;
        int slot = (addr - 0x8000) / 0x2000;   // 0..3
        int bank;
        bool swap = bankSelect_ & 0x40;
        switch (slot) {
        case 0: bank = swap ? prgBanks8k_ - 2 : regs_[6]; break;
        case 1: bank = regs_[7]; break;
        case 2: bank = swap ? regs_[6] : prgBanks8k_ - 2; break;
        default: bank = prgBanks8k_ - 1; break;
        }
        return prg_[(bank % prgBanks8k_) * 0x2000 + (addr & 0x1FFF)];
    }
    void cpuWrite(uint16_t addr, uint8_t v) override {
        if (addr >= 0x6000 && addr < 0x8000) { prgRam_[addr - 0x6000] = v; return; }
        if (addr < 0x8000) return;
        bool even = !(addr & 1);
        if (addr < 0xA000) {
            if (even) bankSelect_ = v;
            else regs_[bankSelect_ & 7] = v;
        } else if (addr < 0xC000) {
            if (even) {
                if (!fourScreen_) mirroring_ = (v & 1) ? Mirroring::Horizontal : Mirroring::Vertical;
            }
            // odd: PRG RAM protect (ignored)
        } else if (addr < 0xE000) {
            if (even) irqLatch_ = v;
            else irqCounter_ = 0;   // reload on next clock
        } else {
            if (even) { irqEnabled_ = false; irqPending_ = false; }
            else irqEnabled_ = true;
        }
    }
    uint8_t ppuRead(uint16_t addr) override { return chr_[chrAddr(addr)]; }
    void ppuWrite(uint16_t addr, uint8_t v) override { if (chrRam_) chr_[chrAddr(addr)] = v; }
    void scanline() override {
        if (irqCounter_ == 0) irqCounter_ = irqLatch_;
        else irqCounter_--;
        if (irqCounter_ == 0 && irqEnabled_) irqPending_ = true;
    }
    bool irqPending() const override { return irqPending_; }
    void irqClear() override { irqPending_ = false; }
private:
    size_t chrAddr(uint16_t addr) {
        bool invert = bankSelect_ & 0x80;
        uint16_t a = invert ? (addr ^ 0x1000) : addr;
        size_t banks1k = chr_.size() / 0x400;
        int bank;
        if (a < 0x800) bank = (regs_[0] & 0xFE) + ((a >> 10) & 1);
        else if (a < 0x1000) bank = (regs_[1] & 0xFE) + ((a >> 10) & 1);
        else bank = regs_[2 + ((a - 0x1000) >> 10)];
        return ((size_t)(bank % banks1k)) * 0x400 + (a & 0x3FF);
    }
    uint8_t bankSelect_ = 0;
    uint8_t regs_[8] = {};
    int prgBanks8k_;
    bool fourScreen_ = false;
    uint8_t irqLatch_ = 0, irqCounter_ = 0;
    bool irqEnabled_ = false, irqPending_ = false;
};

// ------------------------------------------------- Mapper 24/26: Konami VRC6
// Akumajou Densetsu (24, VRC6a) / Madara, Esper Dream 2 (26, VRC6b).
// Adds three expansion sound channels (2 pulse + sawtooth) on the cartridge.
class Mapper6502VRC6 : public Mapper {
public:
    Mapper6502VRC6(std::vector<uint8_t> prg, std::vector<uint8_t> chr, Mirroring m,
                   bool battery, bool swapA0A1)
        : Mapper(std::move(prg), std::move(chr), m, battery), swapA0A1_(swapA0A1) {
        prgBanks16_ = (int)(prg_.size() / 0x4000);
        prgBanks8_ = (int)(prg_.size() / 0x2000);
        prgRam_.resize(0x2000, 0);
    }

    uint8_t cpuRead(uint16_t addr) override {
        if (addr >= 0x6000 && addr < 0x8000) return prgRamEnable_ ? prgRam_[addr - 0x6000] : 0;
        if (addr < 0x8000) return 0;
        int bank;
        if (addr < 0xC000)      bank = (prg16_ % (prgBanks16_ ? prgBanks16_ : 1)) * 2 + ((addr >> 13) & 1);
        else if (addr < 0xE000) bank = prg8_;
        else                    bank = prgBanks8_ - 1;
        return prg_[((size_t)(bank % prgBanks8_)) * 0x2000 + (addr & 0x1FFF)];
    }

    void cpuWrite(uint16_t addr, uint8_t v) override {
        if (addr >= 0x6000 && addr < 0x8000) { if (prgRamEnable_) prgRam_[addr - 0x6000] = v; return; }
        if (addr < 0x8000) return;
        // VRC6b swaps the A0/A1 lines feeding the register decoder
        uint16_t reg = addr & 0xF000;
        int idx = addr & 3;
        if (swapA0A1_) idx = ((idx & 1) << 1) | ((idx >> 1) & 1);

        switch (reg) {
        case 0x8000: prg16_ = v & 0x0F; break;
        case 0x9000: case 0xA000: case 0xB000: {
            if (reg == 0xB000 && idx == 3) { writeBankMode(v); break; }
            audioWrite(reg, idx, v);
            break;
        }
        case 0xC000: prg8_ = v & 0x1F; break;
        case 0xD000: chrReg_[idx] = v; break;
        case 0xE000: chrReg_[4 + idx] = v; break;
        case 0xF000:
            if (idx == 0) irqLatch_ = v;
            else if (idx == 1) {
                irqMode_ = v & 4;
                irqEnable_ = v & 2;
                irqEnableAfterAck_ = v & 1;
                if (irqEnable_) { irqCounter_ = irqLatch_; irqPrescaler_ = 341; }
                irqPending_ = false;
            } else if (idx == 2) {
                irqPending_ = false;
                irqEnable_ = irqEnableAfterAck_;
            }
            break;
        }
    }

    uint8_t ppuRead(uint16_t addr) override {
        size_t banks1k = chr_.size() / 0x400;
        if (!banks1k) return 0;
        int slot = (addr >> 10) & 7;
        int bank;
        switch (chrMode_) {
        case 0:  bank = chrReg_[slot]; break;                          // 8 x 1KB
        case 1:  bank = (chrReg_[slot >> 1] << 1) | (slot & 1); break; // 4 x 2KB
        default: bank = (slot < 4) ? chrReg_[slot]                     // 4 x 1KB + 2 x 2KB
                                   : ((chrReg_[4 + ((slot - 4) >> 1)] << 1) | (slot & 1));
                 break;
        }
        return chr_[((size_t)(bank % (int)banks1k)) * 0x400 + (addr & 0x3FF)];
    }

    // ---- VRC IRQ: prescaler counts 341 "PPU-ish" ticks per scanline in mode 0 ----
    void cpuCycle() override {
        clockAudio();
        if (!irqEnable_) return;
        if (irqMode_) {                       // cycle mode
            clockIrqCounter();
        } else {                              // scanline mode
            irqPrescaler_ -= 3;
            if (irqPrescaler_ <= 0) {
                irqPrescaler_ += 341;
                clockIrqCounter();
            }
        }
    }
    bool irqPending() const override { return irqPending_; }
    void irqClear() override { irqPending_ = false; }

    // ---- expansion audio ----
    bool hasExpansionAudio() const override { return true; }
    int expansionChannel(int ch) const override {
        switch (ch) {
        case 0: return expMute_[0] ? 0 : pulseOut(p1_);
        case 1: return expMute_[1] ? 0 : pulseOut(p2_);
        default: return expMute_[2] ? 0 : sawOut();
        }
    }
    float audioOut() const override {
        int sum = expansionChannel(0) + expansionChannel(1) + expansionChannel(2);
        return sum * expansionGain();
    }
    // 6-bit linear DAC, leveled against the 2A03 mix
    float expansionGain() const override { return 0.0065f; }

private:
    struct Pulse {
        uint8_t volume = 0, duty = 0;
        bool ignoreDuty = false, enabled = false;
        uint16_t freq = 0;
        int timer = 0, step = 15;
    } p1_, p2_;
    struct Saw {
        uint8_t rate = 0, accumulator = 0;
        bool enabled = false;
        uint16_t freq = 0;
        int timer = 0, step = 0;
    } saw_;

    int pulseOut(const Pulse& p) const {
        if (!p.enabled) return 0;
        return (p.ignoreDuty || p.step <= p.duty) ? p.volume : 0;
    }
    int sawOut() const { return saw_.enabled ? (saw_.accumulator >> 3) : 0; }

    void audioWrite(uint16_t reg, int idx, uint8_t v) {
        if (reg == 0x9000 && idx == 3) {        // frequency control
            halt_ = v & 1;
            freqShift_ = (v & 4) ? 8 : ((v & 2) ? 4 : 0);
            return;
        }
        if (reg == 0xB000) {                    // sawtooth
            if (idx == 0) saw_.rate = v & 0x3F;
            else if (idx == 1) saw_.freq = (saw_.freq & 0xF00) | v;
            else {
                saw_.freq = (saw_.freq & 0x0FF) | ((v & 0x0F) << 8);
                saw_.enabled = v & 0x80;
                if (!saw_.enabled) { saw_.accumulator = 0; saw_.step = 0; }
            }
            return;
        }
        Pulse& p = (reg == 0x9000) ? p1_ : p2_;
        if (idx == 0) {
            p.volume = v & 0x0F;
            p.duty = (v >> 4) & 7;
            p.ignoreDuty = v & 0x80;
        } else if (idx == 1) {
            p.freq = (p.freq & 0xF00) | v;
        } else {
            p.freq = (p.freq & 0x0FF) | ((v & 0x0F) << 8);
            p.enabled = v & 0x80;
            if (!p.enabled) p.step = 15;
        }
    }

    void clockPulse(Pulse& p) {
        if (!p.enabled) return;
        if (--p.timer <= 0) {
            p.timer = (p.freq >> freqShift_) + 1;
            p.step = (p.step - 1) & 0x0F;
        }
    }
    void clockAudio() {
        if (halt_) return;
        clockPulse(p1_);
        clockPulse(p2_);
        if (saw_.enabled && --saw_.timer <= 0) {
            saw_.timer = (saw_.freq >> freqShift_) + 1;
            saw_.step++;
            if (saw_.step & 1) saw_.accumulator += saw_.rate;
            if (saw_.step >= 14) { saw_.step = 0; saw_.accumulator = 0; }
        }
    }

    void clockIrqCounter() {
        if (irqCounter_ == 0xFF) { irqCounter_ = irqLatch_; irqPending_ = true; }
        else irqCounter_++;
    }

    void writeBankMode(uint8_t v) {
        chrMode_ = v & 3;
        prgRamEnable_ = v & 0x80;
        if (chrMode_ == 0) {           // CIRAM nametables, mirroring from bits 2-3
            switch ((v >> 2) & 3) {
            case 0: mirroring_ = Mirroring::Vertical; break;
            case 1: mirroring_ = Mirroring::Horizontal; break;
            case 2: mirroring_ = Mirroring::SingleLow; break;
            default: mirroring_ = Mirroring::SingleHigh; break;
            }
        }
    }

    bool swapA0A1_;
    int prgBanks16_ = 1, prgBanks8_ = 1;
    uint8_t prg16_ = 0, prg8_ = 0;
    uint8_t chrReg_[8] = {};
    int chrMode_ = 0;
    bool prgRamEnable_ = true;
    // IRQ
    uint8_t irqLatch_ = 0, irqCounter_ = 0;
    int irqPrescaler_ = 341;
    bool irqMode_ = false, irqEnable_ = false, irqEnableAfterAck_ = false, irqPending_ = false;
    // audio globals
    bool halt_ = false;
    int freqShift_ = 0;
};

// ------------------------------------------------- HARB1 famicart (display cart)
// The HARB1 cartridge (kurogedelic/HARB1, firmware_revB "famicart" mode): a Pi renders
// each frame and the cart's RP2350B serves it to the PPU. The CPU only runs a 1 KiB
// display program at $FC00 (mailbox at $FD80: palette, attributes, OAM) and reports
// the pads by writing 8 bytes to $8000-$8007 every NMI.
// CHR: $0000-$0FFF is one 4 KiB band of the 15360-byte frame (960 tiles), switched every
// 64 lines by counting PPU A12 rises (one per line); $1000-$1FFF is the sprite page.
// Frames are double buffered: a new one is shown from the next frame start (the A12 gap
// of vblank). The host (JS here, the Pi on hardware) pushes frames, sprite pages and the
// mailbox, and reads the pad report. Cart audio: 32 kHz mono from the host.
// iNES image: mapper 0 + "HARB" in header bytes 8-11 (other emulators run it as NROM).
class MapperHarb : public Mapper {
public:
    static constexpr int FRAME = 15360, BAND = 4096, SPRITES = 4096, MAILBOX = 384, SPANS = 32 * 240;
    static constexpr int MB_OFF = 0x180;
    MapperHarb(std::vector<uint8_t> prg, std::vector<uint8_t> chr, Mirroring m, bool battery)
        : Mapper(std::move(prg), std::move(chr), Mirroring::Vertical, battery) {
        (void)m;
        // the display program: the last 1 KiB of PRG (served at $FC00-$FFFF only, as on Rev.B)
        for (int i = 0; i < 1024; i++) prg1k_[i] = prg_[prg_.size() - 1024 + i];
        memset(bands_, 0, sizeof bands_);
        memset(sprites_, 0, sizeof sprites_);
    }
    uint8_t cpuRead(uint16_t addr) override {
        if (addr >= 0xFC00) {
            uint8_t v = prg1k_[addr - 0xFC00];
            if (addr == 0xFE00 + 63 * 4 + 3) oamTag_ = v;   // read by OAM DMA (test probe)
            return v;
        }
        if (addr >= 0x8000) return 0xFF;
        return 0;
    }
    void cpuWrite(uint16_t addr, uint8_t v) override {
        if (addr >= 0x8000 && addr < 0x8008) {
            int i = addr - 0x8000;
            rep_[i] = v;
            if (i == 7 && v == rep_[0]) {
                memcpy(report_, rep_, 8);
                reportSeq_++;
            }
        }
    }
    uint8_t ppuRead(uint16_t addr) override {
        addr &= 0x1FFF;
        if (addr >= 0x1000) return sprites_[front_][addr - 0x1000];
        return bands_[front_][band_][addr];
    }
    void ppuWrite(uint16_t, uint8_t) override {}
    // 8x1 attributes (next-board idea; on Rev.B it needs the CIRAM /CE and PPU /OE mods):
    // while the frame shown came with spans, the cart answers the attribute fetches, one
    // span after another. After a line's A12 rise the PPU fetches 34 tiles: 2 for the next
    // line's start, then 32 more (the last 2 are not shown). Every quadrant gets the span's
    // palette, so the 8 dots of the tile take it. Nametable bytes stay in CIRAM (unchanged).
    bool ntRead(uint16_t addr, uint8_t& v) override {
        if (!spanOn_[front_] || (addr & 0x3FF) < 0x3C0) return false;
        int line = edges_ - 1, k = atCount_++;
        uint8_t p = 0;
        if (line >= 0 && line < 240 && k < 32) p = spans_[front_][line * 32 + k] & 3;
        v = p * 0x55;
        return true;
    }
    // one A12 rise per rendered line (sprite fetches from $1000)
    void scanline() override {
        if (sinceEdge_ > 537) {          // > 300 us without an edge: vblank was here
            edges_ = 0;
            if (ready_) { front_ ^= 1; ready_ = false; }
            band_ = 0;
            // what came in during vblank goes in now, for the next frame (see commit())
            if (held_) { held_ = false; apply(); }
        }
        sinceEdge_ = 0;
        edges_++;
        if (edges_ == 120) {              // test probe: 8x1 on, attribute fetches in the last line
            probe_[3] = spanOn_[front_];
            probe_[4] = (uint8_t)atCount_;
        }
        atCount_ = 0;
        if (edges_ == 65) band_ = 1;
        else if (edges_ == 129) band_ = 2;
        else if (edges_ == 193) band_ = 3;
        if (edges_ == 120) {              // test probe: what this frame shows
            probe_[0] = bands_[front_][3][191 * 16];
            probe_[1] = sprites_[front_][255 * 16];
            probe_[2] = oamTag_;
        }
    }
    void cpuCycle() override {
        if (sinceEdge_ < 100000) sinceEdge_++;
        // cart audio: one 32 kHz sample every 1789773 / 32000 CPU cycles
        audioPhase_ += 32000.0;
        if (audioPhase_ >= 1789773.0) {
            audioPhase_ -= 1789773.0;
            if (audioCount_ > 0) {
                level_ = audio_[audioRead_];
                audioRead_ = (audioRead_ + 1) % AUDIO_CAP;
                audioCount_--;
            }
            consumed_++;
        }
    }
    bool hasExpansionAudio() const override { return true; }
    int expansionChannel(int ch) const override { return ch == 0 && !expMute_[0] ? (int)(level_ * 32767.0f) : 0; }
    float audioOut() const override { return expansionChannel(0) * expansionGain(); }
    float expansionGain() const override { return 0.6f / 32767.0f; }

    // ---- host side (packet types 1, 2, 4 and the report) ----
    // The packets of one game step are staged, then applied together (commit()):
    // frame and sprite page into the back buffer (shown from the next frame start, together),
    // the mailbox into PRG (its OAM is copied by the next NMI, just before that frame start).
    // A step that ends inside vblank, after the NMI already copied OAM, is held until the
    // next frame start; otherwise the BG and sprite patterns would change a frame before the
    // OAM that goes with them (the fighter would glitch and shake).
    void stageFrame(const uint8_t* chr) { memcpy(stFrame_, chr, FRAME); stMask_ |= 1; }
    void stageSprites(const uint8_t* page) { memcpy(stSprites_, page, SPRITES); stMask_ |= 2; }
    void stageMailbox(const uint8_t* mb) { memcpy(stMailbox_, mb, MAILBOX); stMask_ |= 4; }
    void stageSpans(const uint8_t* s) { memcpy(stSpans_, s, SPANS); stMask_ |= 8; }
    void commit() {
        if (!stMask_) return;
        if (sinceEdge_ > 200) held_ = true;   // in vblank (or rendering off): wait for the frame start
        else apply();
    }
    const uint8_t* report() const { return report_; }
    uint32_t reportSeq() const { return reportSeq_; }
    const uint8_t* probe() const { return probe_; }
    void pushAudio(const float* s, int n) {
        for (int i = 0; i < n && audioCount_ < AUDIO_CAP; i++) {
            audio_[audioWrite_] = s[i];
            audioWrite_ = (audioWrite_ + 1) % AUDIO_CAP;
            audioCount_++;
        }
    }
    // samples played since the last call (the host renders as many again)
    int takeConsumed() { int n = consumed_; consumed_ = 0; return n; }
    int audioQueued() const { return audioCount_; }

private:
    void apply() {
        int back = front_ ^ 1;
        if (stMask_ & 3) {
            // a part not sent this step stays as it is shown now
            if (!(stMask_ & 1)) memcpy(bands_[back], bands_[front_], sizeof bands_[0]);
            if (!(stMask_ & 2)) memcpy(sprites_[back], sprites_[front_], SPRITES);
            // spans go with their frame; a frame sent without them is shown with 16x16 attributes
            if (stMask_ & 1) {
                spanOn_[back] = (stMask_ & 8) != 0;
                if (spanOn_[back]) memcpy(spans_[back], stSpans_, SPANS);
            } else {
                spanOn_[back] = spanOn_[front_];
                memcpy(spans_[back], spans_[front_], SPANS);
            }
            if (stMask_ & 1)
                for (int b = 0; b < 4; b++) {
                    int n = b < 3 ? BAND : FRAME - 3 * BAND;
                    memcpy(bands_[back][b], stFrame_ + b * BAND, n);
                    if (n < BAND) memset(bands_[back][b] + n, 0, BAND - n);
                }
            if (stMask_ & 2) memcpy(sprites_[back], stSprites_, SPRITES);
            ready_ = true;
        }
        if (stMask_ & 4) {
            memcpy(prg1k_ + MB_OFF + 1, stMailbox_ + 1, MAILBOX - 1);
            prg1k_[MB_OFF] = stMailbox_[0];   // the version last: the CPU reloads on its change
        }
        stMask_ = 0;
    }

    uint8_t prg1k_[1024];
    uint8_t bands_[2][4][BAND];
    uint8_t sprites_[2][SPRITES];
    uint8_t stFrame_[FRAME], stSprites_[SPRITES], stMailbox_[MAILBOX], stSpans_[SPANS];
    uint8_t spans_[2][SPANS] = {};
    bool spanOn_[2] = {};
    int atCount_ = 0;
    int stMask_ = 0;
    bool held_ = false;
    int front_ = 0, band_ = 0, edges_ = 0, sinceEdge_ = 100000;
    bool ready_ = false;
    uint8_t rep_[8] = {}, report_[8] = {};
    uint32_t reportSeq_ = 0;
    uint8_t oamTag_ = 0, probe_[5] = {};
    static constexpr int AUDIO_CAP = 8192;
    float audio_[AUDIO_CAP] = {};
    int audioRead_ = 0, audioWrite_ = 0, audioCount_ = 0, consumed_ = 0;
    double audioPhase_ = 0;
    float level_ = 0;
};

Mapper* harbMapper(Mapper* m) { return dynamic_cast<MapperHarb*>(m); }
void harbStage(Mapper* m, int type, const uint8_t* p) {
    auto* h = static_cast<MapperHarb*>(m);
    if (type == 1) h->stageFrame(p);
    else if (type == 2) h->stageSprites(p);
    else if (type == 4) h->stageMailbox(p);
    else if (type == 8) h->stageSpans(p);
}
void harbCommit(Mapper* m) { static_cast<MapperHarb*>(m)->commit(); }
const uint8_t* harbProbe(Mapper* m) { return static_cast<MapperHarb*>(m)->probe(); }
const uint8_t* harbReport(Mapper* m) { return static_cast<MapperHarb*>(m)->report(); }
uint32_t harbReportSeq(Mapper* m) { return static_cast<MapperHarb*>(m)->reportSeq(); }
void harbPushAudio(Mapper* m, const float* s, int n) { static_cast<MapperHarb*>(m)->pushAudio(s, n); }
int harbTakeConsumed(Mapper* m) { return static_cast<MapperHarb*>(m)->takeConsumed(); }
int harbAudioQueued(Mapper* m) { return static_cast<MapperHarb*>(m)->audioQueued(); }

// ---------------------------------------------------------------- ROM loader
std::unique_ptr<Mapper> loadRom(const uint8_t* data, size_t size) {
    if (size < 16 || memcmp(data, "NES\x1A", 4) != 0) return nullptr;

    int prgBanks = data[4];
    int chrBanks = data[5];
    uint8_t flags6 = data[6];
    uint8_t flags7 = data[7];
    // Archaic iNES: bytes 12-15 should be zero; if not (e.g. "DiskDude!" garbage),
    // the flags7 upper nibble is unreliable — use only the low nibble of the mapper.
    bool dirtyHeader = data[12] || data[13] || data[14] || data[15];
    int mapperNum = (flags6 >> 4) | (dirtyHeader ? 0 : (flags7 & 0xF0));
    bool battery = flags6 & 0x02;
    bool trainer = flags6 & 0x04;

    Mirroring mirror;
    if (flags6 & 0x08) mirror = Mirroring::FourScreen;
    else mirror = (flags6 & 0x01) ? Mirroring::Vertical : Mirroring::Horizontal;

    size_t offset = 16 + (trainer ? 512 : 0);
    size_t prgSize = (size_t)prgBanks * 0x4000;
    size_t chrSize = (size_t)chrBanks * 0x2000;
    if (offset + prgSize + chrSize > size) return nullptr;

    std::vector<uint8_t> prg(data + offset, data + offset + prgSize);
    std::vector<uint8_t> chr(data + offset + prgSize, data + offset + prgSize + chrSize);

    if (mapperNum == 0 && memcmp(data + 8, "HARB", 4) == 0 && prg.size() >= 1024)
        return std::make_unique<MapperHarb>(std::move(prg), std::move(chr), mirror, battery);
    switch (mapperNum) {
    case 0: return std::make_unique<Mapper0>(std::move(prg), std::move(chr), mirror, battery);
    case 1: return std::make_unique<Mapper1>(std::move(prg), std::move(chr), mirror, battery);
    case 2: return std::make_unique<Mapper2>(std::move(prg), std::move(chr), mirror, battery);
    case 3: return std::make_unique<Mapper3>(std::move(prg), std::move(chr), mirror, battery);
    case 4: return std::make_unique<Mapper4>(std::move(prg), std::move(chr), mirror, battery);
    case 24: return std::make_unique<Mapper6502VRC6>(std::move(prg), std::move(chr), mirror, battery, false);
    case 26: return std::make_unique<Mapper6502VRC6>(std::move(prg), std::move(chr), mirror, battery, true);
    default: return nullptr;
    }
}

} // namespace nes
