/*
 * Audio I/O of the QME-200, reproduced from the original start-up (FUN_0001B780 / FUN_000311DC):
 *   - three ES7243E stereo ADCs on the software I2C bus (0x11 is the clock master, 0x10 / 0x12 slaves);
 *   - two ES8156 stereo DACs on the same bus (0x09 main L / R, 0x08 FX send), left in hardware mode;
 *   - SAI1 as a clock slave, I2S 32-bit, RX on three data lines and TX on two, FIFO combine mode (the
 *     transmitter started by sai_tx_start instead of the original's last writes);
 *   - eDMA channel 0 <- RX (6 words per frame), channel 16 -> TX (4 words per frame), ping-pong buffers of
 *     2 x 64 frames with half / major loop interrupts (IRQ 0), processed in the interrupt.
 * The interrupt follows the input DMA and writes the output half of the same index; the output DMA reads at a
 * phase of its own, set by when the transmitter started (it was 47-48 frames = 1.08 ms after the interrupt on the
 * pedal: a block slower than that was read while being written, a loud noise from about 74 % of DSP load). So the
 * fourth block moves the output DMA back in its ring, once, while the output is still silent, to read each block
 * TX_SLACK frames after the interrupt; the transmit FIFO is kept short (TX_WATERMARK) to give back some latency.
 * Buffers live in the first 16 KB of the OCRAM, which the MPU keeps non-cacheable.
 */
#include "board/qme200/board.h"
#include "board/qme200/board_v122.h"
#include "board/qme200/regs.h"
#include "platform/audio.h"
#include "platform/time.h"

#define RX_LEN (2 * AUDIO_FRAMES * AUDIO_IN_WORDS)
#define TX_LEN (2 * AUDIO_FRAMES * AUDIO_OUT_WORDS)
#define TX_SLACK     57u            /* frames from the interrupt to the output DMA's first read of the block: 1.29 ms,
                                       room for the 1.25 ms the overload guard lets a block take (engine/overload.h) */
#define TX_WATERMARK 4u             /* TCR1.TFW: the DMA refills each transmit FIFO at 4 words (the original's 16) */
#define PHASE_AT     4u             /* the block that sets the output's phase (and checks it again 4 later) */
#define SETTLED_AT   16u            /* the timing counts from here on */
#define SAI_FEF      (1u << 18)     /* TCSR: FIFO error (an underrun), written 1 to clear */

__attribute__((section(".dma_buffers"), aligned(32))) static int32_t rx_buf[RX_LEN];
__attribute__((section(".dma_buffers"), aligned(32))) static int32_t tx_buf[TX_LEN];

static const struct i2c_bus codec_bus = { .scl_gpio = GPIO1, .scl = 25, .sda_gpio = GPIO1, .sda = 10, .half_us = 5 };

static audio_callback callback;
static volatile uint32_t blocks, late;
static volatile struct audio_tx_timing txt = { 0xFFFF, 0, 0xFFFF, 0, 0, 0, 0 };
static uint32_t since_start;                    /* blocks since audio_start, up to SETTLED_AT */

int audio_streaming(void) { return callback != 0; }
uint32_t audio_blocks(void) { return blocks; }
uint32_t audio_late_blocks(void) { return late; }

void audio_tx_timing(struct audio_tx_timing *out, int reset)
{
    uint32_t primask;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(primask) :: "memory");
    out->slack_min = txt.slack_min;
    out->slack_max = txt.slack_max;
    out->margin_min = txt.margin_min;
    out->pad = 0;
    out->late = txt.late;
    out->blocks = txt.blocks;
    out->underruns = txt.underruns;
    if (reset) {
        txt.slack_min = txt.margin_min = 0xFFFF;
        txt.slack_max = 0;
        txt.late = txt.blocks = txt.underruns = 0;
    }
    __asm volatile("msr primask, %0" :: "r"(primask) : "memory");
}

/* frames until the TX DMA reads frame `start` of its ring (CITER: the words it has left in the major loop) */
static unsigned tx_frames_to(unsigned start)
{
    unsigned pos = (TX_LEN - R16(DMA_TCD(16) + 0x16)) / AUDIO_OUT_WORDS;
    return (start + 2u * AUDIO_FRAMES - pos) % (2u * AUDIO_FRAMES);
}

/* The output DMA `frames` further back in its ring (it plays them once more; a negative move, mod the ring, is
   forward): whole frames, so every word stays on its own output. Its request is off for the few instructions it
   takes; the FIFO plays on. */
static void tx_move_back(unsigned frames)
{
    uint32_t t = DMA_TCD(16);
    R8(DMA0_CERQ) = 16;
    for (int i = 0; i < 1000 && (R16(t + 0x1c) & 0x40u); i++) {}      /* CSR.ACTIVE: a word in flight */
    unsigned pos = TX_LEN - R16(t + 0x16);
    unsigned at = (pos + TX_LEN - frames % (2u * AUDIO_FRAMES) * AUDIO_OUT_WORDS) % TX_LEN;
    R32(t + 0x00) = (uint32_t)(uintptr_t)(tx_buf + at);
    R16(t + 0x16) = (uint16_t)(TX_LEN - at);
    R8(DMA0_SERQ) = 16;
}

/* a crash (safety.c): from now on the DMA streams zeros to the outputs */
void audio_silence(void)
{
    callback = 0;
    for (int i = 0; i < TX_LEN; i++)
        tx_buf[i] = 0;
}

/*
 * The start's hold. As the pedal is switched on the three input converters first give a large offset that dies away
 * (AUX IN's at full scale: it is not differential like the guitar and the return), then wake up one at a time with
 * a jump to the rail, the last one 0.9 s after the first block, and are back at rest at 1.5 - 1.6 s; the input
 * mode's switches are thrown with the first key read, 0.5 s in (measured on the pedal, 2026-12-22). All of it
 * went into the chain and to the outputs: a pop as the screen lit, heard on the phones. So the six input words are
 * silence and so are the outputs until every word's offset has been small for a while, at least HOLD_MIN and at
 * most HOLD_MAX, and then both come up together over 0.3 s. The chain runs meanwhile, on silence. Built for size and
 * never inlined: these run for the first seconds only, and unrolled as the optimiser likes them they took 6 KB of
 * the ITCM. (The pop before that, with the screen still dark, is the analog section being switched on in board.c:
 * the original firmware has it too, and nothing written here reaches it.)
 */
#define HOLD_CODE __attribute__((noinline, minsize))
#define HOLD_MIN     827u                       /* blocks: 1.2 s */
#define HOLD_MAX     2067u                      /* 3 s, whatever the inputs do (someone playing all along) */
#define HOLD_QUIET   172u                       /* 0.25 s with every offset under HOLD_DC */
#define HOLD_DC      (32 << 16)                 /* -60 dBFS */
#define HOLD_ONE     (1 << 30)
#define HOLD_STEP    81050                      /* a frame of the fade: HOLD_ONE over 0.3 s */
enum { HOLD_SILENT, HOLD_FADE, HOLD_OPEN };
static struct {
    uint8_t state;
    uint32_t n, quiet;                          /* blocks held, blocks in a row with the inputs at rest */
    int32_t dc[AUDIO_IN_WORDS];                 /* each word's offset, smoothed over 46 ms */
    int32_t gain;                               /* the fade, at the block's first frame */
} hold;

static inline int32_t hold_scale(int32_t v, int32_t gain)
{
    return (int32_t)(((int64_t)v * gain) >> 30);
}

HOLD_CODE static void hold_in(int32_t *in)
{
    if (hold.state == HOLD_FADE) {
        int32_t g = hold.gain;
        for (int f = 0; f < AUDIO_FRAMES; f++, g += HOLD_STEP)
            for (int c = 0; c < AUDIO_IN_WORDS; c++)
                in[f * AUDIO_IN_WORDS + c] = hold_scale(in[f * AUDIO_IN_WORDS + c], g > HOLD_ONE ? HOLD_ONE : g);
        return;
    }
    int quiet = 1;
    for (int c = 0; c < AUDIO_IN_WORDS; c++) {
        int64_t sum = 0;
        for (int f = 0; f < AUDIO_FRAMES; f++)
            sum += in[f * AUDIO_IN_WORDS + c];
        int32_t mean = (int32_t)(sum / AUDIO_FRAMES);
        hold.dc[c] = hold.n ? hold.dc[c] + (mean - hold.dc[c]) / 32 : mean;
        if (hold.dc[c] >= HOLD_DC || hold.dc[c] <= -HOLD_DC)
            quiet = 0;
    }
    hold.quiet = quiet ? hold.quiet + 1 : 0;
    for (int i = 0; i < AUDIO_FRAMES * AUDIO_IN_WORDS; i++)
        in[i] = 0;
}

HOLD_CODE static void hold_out(int32_t *out)
{
    if (hold.state == HOLD_FADE) {
        int32_t g = hold.gain;
        for (int f = 0; f < AUDIO_FRAMES; f++, g += HOLD_STEP)
            for (int c = 0; c < AUDIO_OUT_WORDS; c++)
                out[f * AUDIO_OUT_WORDS + c] = hold_scale(out[f * AUDIO_OUT_WORDS + c], g > HOLD_ONE ? HOLD_ONE : g);
        hold.gain = g;
        if (g >= HOLD_ONE)
            hold.state = HOLD_OPEN;
        return;
    }
    for (int i = 0; i < AUDIO_FRAMES * AUDIO_OUT_WORDS; i++)
        out[i] = 0;
    hold.n++;
    if ((hold.n >= HOLD_MIN && hold.quiet >= HOLD_QUIET) || hold.n >= HOLD_MAX) {
        hold.state = HOLD_FADE;
        hold.gain = 0;
    }
}

void dma0_dma16_irq(void)
{
    uint32_t flags = R32(DMA0_INT);
    R8(DMA0_CINT) = 16;
    if (!(flags & 1u))
        return;
    R8(DMA0_CINT) = 0;
    /* CITER counts down: still in the first half means the second half has just been filled */
    int half = R16(DMA_TCD(0) + 0x16) > AUDIO_FRAMES * AUDIO_IN_WORDS ? 1 : 0;
    const int32_t *in = rx_buf + half * AUDIO_FRAMES * AUDIO_IN_WORDS;
    int32_t *out = tx_buf + half * AUDIO_FRAMES * AUDIO_OUT_WORDS;
    unsigned start = (unsigned)half * AUDIO_FRAMES, before = tx_frames_to(start);
    if (since_start < SETTLED_AT) {
        since_start++;
        if ((since_start == PHASE_AT || since_start == 2 * PHASE_AT) && before != TX_SLACK) {
            tx_move_back(TX_SLACK + 2u * AUDIO_FRAMES - before);
            before = tx_frames_to(start);
        }
        if (since_start == SETTLED_AT) {
            txt.slack_min = txt.margin_min = 0xFFFF;
            txt.slack_max = 0;
            txt.late = txt.blocks = txt.underruns = 0;
        }
    }
    if (hold.state != HOLD_OPEN)
        hold_in((int32_t *)(uintptr_t)in);      /* the block is this interrupt's until the DMA comes round */
    if (callback)
        callback(in, out, AUDIO_FRAMES);
    if (hold.state != HOLD_OPEN)
        hold_out(out);
    blocks++;
    /* the TX DMA only moves forward (less than a block while this ran): a distance that grew means it went past
       the block's start, one over a block that it was already inside it */
    unsigned after = tx_frames_to(start);
    if (before < txt.slack_min)
        txt.slack_min = (uint16_t)before;
    if (before > txt.slack_max)
        txt.slack_max = (uint16_t)before;
    if (after > before || before > AUDIO_FRAMES)
        txt.late++;
    else if (after < txt.margin_min)
        txt.margin_min = (uint16_t)after;
    txt.blocks++;
    uint32_t tcsr = R32(SAI1_TCSR);
    if (tcsr & SAI_FEF) {
        txt.underruns++;
        R32(SAI1_TCSR) = tcsr;                  /* the flags written back (1) are cleared, the rest kept */
    }
    if (R32(DMA0_INT) & 1u)                     /* the next half completed while processing */
        late++;
}

static void dma_setup(void)
{
    R32(DMA0_ERQ) = 0;
    /* minor loop mapping + halt on error; keeps GRP1PRI = 1 (writing 0x82 alone gives both channel groups
       the same priority and the eDMA refuses every transfer, seen on the pedal) */
    R32(DMA0_CR) = 0x482u;
    R8(DMA0_CR + 0x1e) = 0x40u;                 /* CERR: clear all errors */
    R32(DMA0_INT) = 0xffffffffu;
    R32(DMA0_ERR) = 0xffffffffu;
    for (int i = 0; i < RX_LEN; i++)
        rx_buf[i] = 0;
    for (int i = 0; i < TX_LEN; i++)
        tx_buf[i] = 0;

    R32(DMAMUX(0)) = 0x13u;                     /* SAI1 RX request */
    R32(DMAMUX(0)) = 0x80000013u;
    uint32_t t = DMA_TCD(0);
    R32(t + 0x00) = SAI1_RDR0;
    R16(t + 0x04) = 0;
    R16(t + 0x06) = 0x0202u;                    /* 32-bit transfers */
    R32(t + 0x08) = 4;
    R32(t + 0x0c) = 0;
    R32(t + 0x10) = (uint32_t)(uintptr_t)rx_buf;
    R16(t + 0x14) = 4;
    R16(t + 0x16) = RX_LEN;
    R32(t + 0x18) = (uint32_t)-(RX_LEN * 4);
    R16(t + 0x1c) = 6;                          /* interrupt at half and at the end */
    R16(t + 0x1e) = RX_LEN;
    R8(DMA0_SERQ) = 0;

    R32(DMAMUX(16)) = 0x14u;                    /* SAI1 TX request */
    R32(DMAMUX(16)) = 0x80000014u;
    t = DMA_TCD(16);
    R32(t + 0x00) = (uint32_t)(uintptr_t)tx_buf;
    R16(t + 0x04) = 4;
    R16(t + 0x06) = 0x0202u;
    R32(t + 0x08) = 4;
    R32(t + 0x0c) = (uint32_t)-(TX_LEN * 4);
    R32(t + 0x10) = SAI1_TDR0;
    R16(t + 0x14) = 0;
    R16(t + 0x16) = TX_LEN;
    R32(t + 0x18) = 0;
    R16(t + 0x1c) = 6;
    R16(t + 0x1e) = TX_LEN;
    R8(DMA0_SERQ) = 16;
}

static void codec_write(uint8_t addr, uint8_t reg, uint8_t value)
{
    const uint8_t msg[2] = { reg, value };
    for (int attempt = 0; attempt < 3; attempt++) {
        if (i2c_write(&codec_bus, addr, msg, 2))
            return;
        time_delay_ms(2);
    }
}

void audio_set_input_mode(int mode)
{
    /* virtual pins 0x19 / 0x1A (byte 3, bits 1 and 2) = inverted bits 0 and 1 of the mode */
    uint8_t b = (uint8_t)(shift_reg_out[3] & ~6u);
    if (!(mode & 1))
        b |= 2u;
    if (!(mode & 2))
        b |= 4u;
    shift_reg_out[3] = b;
}

#define SAI_ENABLED     (1u << 31)              /* TCSR: the transmitter runs */
#define SAI_FIFO_RESET  (1u << 25)
#define SAI_FLAGS       (7u << 18)              /* word start, sync error, FIFO error: written 1 to clear */
#define SAI_DMA         1u                      /* FIFO request to the DMA */

/*
 * The transmitter's start. FIFO combine hands the words the DMA writes to the two transmit FIFOs in turn (main
 * L, FX send, main R, unused). The original's table enables the DMA request and then resets the FIFO again,
 * three times: the words the DMA has put in by then are dropped, and an odd number of them puts every word on
 * the other line. As the pedal is switched on none happens to be dropped, but a second run of the table on the
 * running pedal gave main L the FX send's word every time (the converter clock test, 2026-11-22). So the table's
 * writes to the transmit control register go out without the enable and without the DMA request, and here the
 * FIFO is reset for the last time before the DMA may write, then filled, and only then the transmitter runs:
 * ten starts in a row on the pedal, each with every word on its own output and the same delay as before.
 */
static void sai_tx_start(void)
{
    R32(SAI1_TCR1) = TX_WATERMARK;
    R32(SAI1_TCSR) = SAI_FIFO_RESET;
    R32(SAI1_TCSR) = SAI_DMA;
    time_delay_ms(1);
    R32(SAI1_TCSR) = SAI_ENABLED | SAI_DMA;
    time_delay_ms(1);
    R32(SAI1_TCSR) = SAI_ENABLED | SAI_DMA | SAI_FLAGS;     /* an underrun at the start, if any: go on from it */
}

int audio_start(audio_callback cb)
{
    callback = cb;
    since_start = 0;
    hold.state = HOLD_SILENT;
    hold.n = hold.quiet = 0;
    dma_setup();
    i2c_bus_clear(&codec_bus);
    for (unsigned i = 0; i < sizeof audio_v122 / sizeof audio_v122[0]; i++) {
        const uint32_t *op = audio_v122[i];
        if (op[0] == AUDIO_I2C) {
            codec_write((uint8_t)op[1], (uint8_t)op[2], (uint8_t)op[3]);
            if (op[2] == 0 && (op[3] & 0x80u))
                time_delay_ms(5);               /* after a reset write */
        } else if (op[1] == SAI1_TCSR) {
            R32(op[1]) = op[2] & ~(SAI_ENABLED | SAI_DMA);  /* the transmitter starts in sai_tx_start */
        } else {
            R32(op[1]) = op[2];
        }
    }
    sai_tx_start();
    /* running state of the shift register outputs; byte 3 bits 1-2 = the input mode (audio_set_input_mode) */
    for (int i = 0; i < 4; i++)
        shift_reg_out[i] = shift_final_v122[i];
    audio_set_input_mode(0);
    R8(NVIC_IPR + 0) = 0x20;                    /* below the USB (usb_dcd.c) and MIDI (midi_hw.c) interrupts */
    R32(NVIC_ISER) = 1u;                        /* IRQ 0: eDMA channels 0 / 16 */
    return 0;
}
