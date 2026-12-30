/*
 * waveod-sim: runs the application on the PC against a firmware image and a control script.
 *
 *   waveod-sim --fw QME-200_FW_USB_V1.2.2.bin [--flash DUMP] [--lang N] [--theme N] [--out DIR] [--hold B]
 *              [--crash C,P,S,T,N[,A]]
 *              COMMAND...
 *
 * --flash DUMP: a pedal's whole flash (8 MB) in place of the update's sections. --lang N: the screens' language
 * (ui/i18n_msgs.h enum i18n_lang, 0 = English) whatever the settings say. --theme N: their colours (ui/theme.h
 * enum theme_id, 0 = Dark); the command theme:N changes them on the way.
 *
 * --hold B: button B held at power-up (EXIT = safe mode). --crash: the previous run ended in a crash of cause C
 * (enum crash_cause) in preset P, slot S (255 = none), T s after its start-up, the Nth in a row, A = 1 in audio.
 *
 * Commands:
 *   press:B      press and release button B (MENU EXIT EFX SAVE DRUM GLOBAL CTRL EXP A B C D UP DOWN FS1 FS2);
 *                several at once with +, e.g. press:A+B
 *   hold:B       long press
 *   turn:E:N     turn encoder E (MENU K1 K2 K3) by N detents
 *   pot:P:V      set MASTER / EXP1 / EXP2 to V (0..4095)
 *   tap:X,Y      touch and release at display pixel X,Y
 *   long:X,Y     touch for a second
 *   drag:X0,Y0:X1,Y1   touch at X0,Y0, slide to X1,Y1 in 200 ms, release
 *   down:X,Y / move:X,Y / up   one touch in steps (move slides there in 100 ms), e.g. to take shots mid-drag
 *   tone:HZ[:IN] a test tone on the guitar input, or on IN = RTN (FX return) / AUX (AUX IN); tone:0 = silence
 *   aux:N        the AUX IN level, 0..100, as GLOBAL sets it (not stored)
 *   rin:ROW:K    row ROW's (0..2) input: LINK IN RTN AUX, or SPLIT,FROM,COL (the third row: a copy of row FROM
 *                taken before column COL)
 *   rout:ROW:K   row ROW's output: LINK OUT SND, or MERGE,TO,COL (the third row, into row TO before column COL)
 *   sout=PATH    the FX send into PATH from now on, float32 (1.0 = the converters' full scale)
 *   cc:N:V       MIDI control change N at value V on the TRS input (channel 1)
 *   midiout      print what the TRS output sent since the last time (hex)
 *   loop:OUT:N   a cable from OUT (L, R, SEND; off) to the input (SEND: the FX return; AUX: from L to AUX IN), N
 *                samples beyond the buffers' LAT_BUFFERS (the latency test)
 *   wait:MS      let time pass
 *   mem          print the UI heap's use (on the PC pointers are twice the pedal's: an upper bound for it)
 *   status:HEX   bytes that stand for the status of the block an editor shows (the simulator runs no module, so
 *                no block of the library gives its own: sdk/wvfx.h); status: alone takes them away
 *   shot:NAME    save the screen as DIR/NAME.png
 *   wav=PATH[|DB]  a WAV file on the guitar input from now on (its first channel; DB: gain), at the level USB
 *                playback channel 3 (re-amping) brings into the chain at full scale
 *   rec=PATH     the screen into PATH from now on, 30 frames a second of simulated time, raw 0x00RRGGBB
 *                (ffmpeg -f rawvideo -pix_fmt bgr0 -s 480x272 -r 30); recstop closes it
 *   update:P:N   the firmware update's screen (ui/update_screen.h) in phase P (0 receiving, 1 writing, 2 done,
 *                3 failed) at N percent; update:-1 takes it away. No time may pass while it shows (shot: only)
 *   flash=PATH   the whole flash (8 MB) as it is now into PATH: run again with --flash PATH and the pedal starts
 *                as after a power cycle (what was stored is there)
 *   preset:N     load preset N (0..239) as the editor protocol does
 *   aout=PATH    the outputs (L, R) into PATH from now on, float32 pairs (1.0 = the converters' full scale)
 *   at:MS        let time pass up to MS ms after the last rec= (the script's start before one)
 *   hold:B:MS    B held MS ms *   leds         print the footswitch LEDs
 *   bdown:B / bup:B  button B down / up, no time passing (wait: between them)
 *   mode:N       the footswitch mode (0 preset, 1 stomp, 2 scenes), as the MODE function sets it
 *   held:K:SLOT  a while held link on footswitch K (A..D) in the mode playing: the block in SLOT on while it is down;
 *                the key's press group made the preset's first, as the control screens do
 *   rig          print the active scene, the blocks used and on, each scene's blocks and the modified flag
 *   window[:N]   the screen in a window N times its size (1..4, 2 if not given), played with the mouse and the
 *                keyboard (the keys are printed); the script goes on when it is closed. Windows only
 */
#include "app/app.h"
#include "engine/audio_engine.h"
#include "model/rig.h"
#include "model/settings.h"
#include "platform/audio.h"
#include "platform/display.h"
#include "host/host.h"
#include "platform/controls.h"
#include "platform/safety.h"
#include "ui/ui.h"
#include "ui/block_ui.h"
#include "model/control.h"
#include "ui/footswitch.h"
#include "ui/ui_internal.h"
#include <lvgl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STEP_MS 20                      /* the gestures' steps */
#define TICK_MS 10                      /* the main loop's */
#define REC_FPS 30

static uint32_t sim_ms;                 /* since the script started */
static long audio_done;                 /* blocks run: sim_ms in samples / AUDIO_FRAMES */
static FILE *rec;                       /* rec=: frames, raw 0x00RRGGBB (ffmpeg -f rawvideo -pix_fmt bgr0) */
static double rec_next;
static uint32_t mark_ms;                /* at: counts from here (the last rec=) */

static const struct { const char *name; uint32_t mask; } buttons[] = {
    { "MENU", BTN_MENU }, { "EXIT", BTN_EXIT }, { "EFX", BTN_EFX }, { "SAVE", BTN_SAVE },
    { "DRUM", BTN_DRUM }, { "GLOBAL", BTN_GLOBAL }, { "CTRL", BTN_CTRL }, { "EXP", BTN_EXP },
    { "A", BTN_FS_A }, { "B", BTN_FS_B }, { "C", BTN_FS_C }, { "D", BTN_FS_D },
    { "UP", BTN_BANK_UP }, { "DOWN", BTN_BANK_DOWN }, { "FS1", BTN_EXT1 }, { "FS2", BTN_EXT2 },
};
static const char *const encoders[ENC_COUNT] = { "MENU", "K1", "K2", "K3" };
static const char *const pots[POT_COUNT] = { "MASTER", "EXP1", "EXP2" };

/* later:MS:B: B pressed MS after the last rec=, even inside a long job of the main loop (a capture's EXIT) */
static uint32_t later_at, later_mask;
static int later_state, later_polls;     /* 1 waiting, 2 held */

static void later_step(void)
{
    if (later_state == 1 && sim_ms >= later_at) {
        host_buttons_set(later_mask, 1);
        later_state = 2;
        later_polls = 0;
    } else if (later_state == 2 && sim_ms >= later_at + 60 && ++later_polls >= 3) {
        host_buttons_set(later_mask, 0);
        later_state = 0;
    }
}

static void run(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += TICK_MS) {
        host_time_advance(TICK_MS);
        sim_ms += TICK_MS;
        long want = (long)((uint64_t)sim_ms * 44100 / 1000 / AUDIO_FRAMES);
        host_audio_run((int)(want - audio_done));
        audio_done = want;
        later_step();
        app_step();
        while (rec && sim_ms >= rec_next) {
            fwrite(host_display_pixels(), 4, DISPLAY_W * DISPLAY_H, rec);
            rec_next += 1000.0 / REC_FPS;
        }
    }
}

/* time_delay_ms in the main loop's code (a capture's minutes): the audio of that time runs meanwhile, the frames
   recorded, as on the pedal where the interrupt goes on */
static void delay_audio(uint32_t ms)
{
    host_time_advance(ms);
    sim_ms += ms;
    later_step();
    long want = (long)((uint64_t)sim_ms * 44100 / 1000 / AUDIO_FRAMES);
    host_audio_run((int)(want - audio_done));
    audio_done = want;
    while (rec && sim_ms >= rec_next) {
        fwrite(host_display_pixels(), 4, DISPLAY_W * DISPLAY_H, rec);
        rec_next += 1000.0 / REC_FPS;
    }
}

static uint32_t button(const char *name)
{
    char one[16];
    uint32_t mask = 0;
    while (*name) {
        unsigned n = 0;
        while (name[n] && name[n] != '+' && n + 1 < sizeof one) {
            one[n] = name[n];
            n++;
        }
        one[n] = 0;
        name += n + (name[n] == '+');
        unsigned i = 0;
        while (i < sizeof buttons / sizeof buttons[0] && strcmp(buttons[i].name, one) != 0)
            i++;
        if (i == sizeof buttons / sizeof buttons[0]) {
            fprintf(stderr, "unknown button %s\n", one);
            exit(2);
        }
        mask |= buttons[i].mask;
    }
    return mask;
}

static int lookup(const char *const *names, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (strcmp(names[i], name) == 0)
            return i;
    fprintf(stderr, "unknown control %s\n", name);
    exit(2);
}

static int touch_x, touch_y;            /* finger of down / move / up */
static const char *window_dir;          /* where the window's own commands (its pictures) write */

static void command(const char *cmd, const char *out_dir);

static void window_command(const char *cmd)
{
    command(cmd, window_dir);
}

static void command(const char *cmd, const char *out_dir)
{
    char a[32] = "", b[64] = "", c[32] = "";
    if (strncmp(cmd, "wav=", 4) == 0) {             /* wav=PATH[|DB] (a path has colons) */
        char path[512];
        double db = 0;
        snprintf(path, sizeof path, "%s", cmd + 4);
        char *bar = strchr(path, '|');
        if (bar) {
            *bar = 0;
            db = atof(bar + 1);
        }
        if (host_audio_wav(path, db) != 0) {
            fprintf(stderr, "cannot read %s\n", path);
            exit(2);
        }
        return;
    }
    if (strncmp(cmd, "aout=", 5) == 0) {            /* aout=PATH: the outputs L, R from now on, float32 pairs */
        if (host_audio_out(cmd + 5) != 0) {
            fprintf(stderr, "cannot write %s\n", cmd + 5);
            exit(2);
        }
        return;
    }
    if (strncmp(cmd, "sout=", 5) == 0) {            /* sout=PATH: the FX send from now on, float32 */
        if (host_audio_send(cmd + 5) != 0) {
            fprintf(stderr, "cannot write %s\n", cmd + 5);
            exit(2);
        }
        return;
    }
    if (strncmp(cmd, "flash=", 6) == 0) {           /* flash=PATH: the 8 MB as they are now, for a later --flash */
        FILE *f = fopen(cmd + 6, "wb");
        if (!f || fwrite(host_flash_image(), 1, 8u << 20, f) != 8u << 20) {
            fprintf(stderr, "cannot write %s\n", cmd + 6);
            exit(2);
        }
        fclose(f);
        return;
    }
    if (strncmp(cmd, "rec=", 4) == 0) {             /* rec=PATH: frames from now on, REC_FPS a second */
        if (rec)
            fclose(rec);
        rec = fopen(cmd + 4, "wb");
        if (!rec) {
            fprintf(stderr, "cannot write %s\n", cmd + 4);
            exit(2);
        }
        rec_next = sim_ms;
        mark_ms = sim_ms;
        return;
    }
    sscanf(cmd, "%31[^:]:%63[^:]:%31s", a, b, c);
    if (strcmp(a, "recstop") == 0) {
        if (rec)
            fclose(rec);
        rec = 0;
    } else if (strcmp(a, "bdown") == 0 || strcmp(a, "bup") == 0) {     /* no time passes: at: times them */
        host_buttons_set(button(b), a[1] == 'd');
    } else if (strcmp(a, "tdown") == 0) {
        sscanf(b, "%d,%d", &touch_x, &touch_y);
        host_touch_set(1, touch_x, touch_y);
    } else if (strcmp(a, "tup") == 0) {
        host_touch_set(0, touch_x, touch_y);
    } else if (strcmp(a, "enc") == 0) {
        host_encoder_turn(lookup(encoders, ENC_COUNT, b), atoi(c));
    } else if (strcmp(a, "preset") == 0) {         /* preset:N (0..239), as the editor protocol loads one */
        rig_load(app_rig(), atoi(b));
        run(200);
    } else if (strcmp(a, "later") == 0 && c[0]) {   /* later:MS:B: B pressed MS after the last rec= */
        later_at = mark_ms + (uint32_t)atoi(b);
        later_mask = button(c);
        later_state = 1;
    } else if (strcmp(a, "at") == 0) {               /* at:MS: let time pass up to MS after the last rec= */
        uint32_t t = mark_ms + (uint32_t)atoi(b);
        if (t > sim_ms)
            run(t - sim_ms);
    } else if (strcmp(a, "hold") == 0 && c[0]) {     /* hold:B:MS: held that long */
        uint32_t m = button(b);
        host_buttons_set(m, 1);
        run((uint32_t)atoi(c));
        host_buttons_set(m, 0);
        run(60);
    } else if (strcmp(a, "press") == 0 || strcmp(a, "hold") == 0) {
        uint32_t m = button(b);
        host_buttons_set(m, 1);
        run(strcmp(a, "hold") == 0 ? 800 : 60);
        host_buttons_set(m, 0);
        run(60);
    } else if (strcmp(a, "turn") == 0) {
        host_encoder_turn(lookup(encoders, ENC_COUNT, b), atoi(c));
        run(120);
    } else if (strcmp(a, "pot") == 0) {
        host_pot_set(lookup(pots, POT_COUNT, b), (uint16_t)atoi(c));
        run(100);
    } else if (strcmp(a, "tap") == 0 || strcmp(a, "long") == 0) {
        int x = 0, y = 0;
        sscanf(b, "%d,%d", &x, &y);
        host_touch_set(1, x, y);
        run(strcmp(a, "long") == 0 ? 1000 : 80);
        host_touch_set(0, x, y);
        run(100);
    } else if (strcmp(a, "drag") == 0) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        sscanf(b, "%d,%d", &x0, &y0);
        sscanf(c, "%d,%d", &x1, &y1);
        host_touch_set(1, x0, y0);
        run(STEP_MS * 2);
        for (int i = 1; i <= 10; i++) {
            host_touch_set(1, x0 + (x1 - x0) * i / 10, y0 + (y1 - y0) * i / 10);
            run(STEP_MS);
        }
        host_touch_set(0, x1, y1);
        run(100);
    } else if (strcmp(a, "down") == 0) {
        sscanf(b, "%d,%d", &touch_x, &touch_y);
        host_touch_set(1, touch_x, touch_y);
        run(STEP_MS * 2);
    } else if (strcmp(a, "move") == 0) {
        int x = 0, y = 0;
        sscanf(b, "%d,%d", &x, &y);
        for (int i = 1; i <= 5; i++) {
            host_touch_set(1, touch_x + (x - touch_x) * i / 5, touch_y + (y - touch_y) * i / 5);
            run(STEP_MS);
        }
        touch_x = x;
        touch_y = y;
    } else if (strcmp(a, "up") == 0) {
        host_touch_set(0, touch_x, touch_y);
        run(100);
    } else if (strcmp(a, "tone") == 0) {
        host_audio_tone(strcmp(c, "RTN") == 0 ? 1 : strcmp(c, "AUX") == 0 ? 2 : 0, atof(b), 0.05);
        run(200);
    } else if (strcmp(a, "aux") == 0) {         /* aux:N: the AUX IN level as GLOBAL sets it (not stored) */
        engine_set_aux_level(atoi(b));
        run(200);
    } else if (strcmp(a, "rin") == 0 || strcmp(a, "rout") == 0) {    /* a row's end, as the chain screen sets it */
        static const char *const ins[] = { "LINK", "IN", "RTN", "AUX", "SPLIT" };
        static const char *const outs[] = { "LINK", "OUT", "SND", "MERGE" };
        char kind[16] = "";
        int other = 0, col = 3, in = a[1] == 'i';
        sscanf(c, "%15[^,],%d,%d", kind, &other, &col);
        int k = lookup(in ? ins : outs, in ? 5 : 4, kind);
        int ok = in ? rig_route_in(app_rig(), atoi(b), k, other, col) : rig_route_out(app_rig(), atoi(b), k, other, col);
        if (!ok)
            printf("%s refused\n", cmd);
        run(100);
    } else if (strcmp(a, "loop") == 0) {
        int aux = strcmp(b, "AUX") == 0;
        host_audio_loop(aux || strcmp(b, "L") == 0 ? 0 : strcmp(b, "R") == 0 ? 2 : strcmp(b, "SEND") == 0 ? 1 : -1, aux,
                        atoi(c));
        run(STEP_MS);
    } else if (strcmp(a, "cc") == 0) {
        uint8_t msg[3] = { 0xB0, (uint8_t)(atoi(b) & 0x7f), (uint8_t)(atoi(c) & 0x7f) };
        host_midi_in(msg, 3);
        run(60);
    } else if (strcmp(a, "midiout") == 0) {
        uint8_t buf[256];
        int n = host_midi_out(buf, sizeof buf);
        printf("midi out:");
        for (int i = 0; i < n; i++)
            printf(" %02X", buf[i]);
        printf("\n");
    } else if (strcmp(a, "mem") == 0) {         /* the UI heap (LV_MEM_SIZE, config/lv_conf.h): what the screens take */
        lv_mem_monitor_t mon;
        lv_mem_monitor(&mon);
        printf("ui heap: %u of %u bytes used, %u at most so far, largest free %u\n", (unsigned)(mon.total_size - mon.free_size),
               (unsigned)mon.total_size, (unsigned)mon.max_used, (unsigned)mon.free_biggest_size);
    } else if (strcmp(a, "status") == 0) {      /* what a block's editor is given as its block's status */
        uint8_t bytes[128];
        int n = 0;
        const char *hex = strchr(cmd, ':');     /* (not b: a status is longer than a command's other arguments) */
        for (const char *h = hex ? hex + 1 : b; h[0] && h[1] && n < (int)sizeof bytes; h += 2) {
            unsigned v = 0;
            sscanf(h, "%2x", &v);
            bytes[n++] = (uint8_t)v;
        }
        block_ui_fake_status(bytes, n);
        run(120);
    } else if (strcmp(a, "window") == 0) {
        window_dir = out_dir;
        host_window(run, window_command, out_dir, b[0] ? atoi(b) : 2);
    } else if (strcmp(a, "theme") == 0) {        /* as the settings screen sets it */
        app_settings()->theme = (uint8_t)atoi(b);
        settings_apply(app_settings());
        run(STEP_MS);
    } else if (strcmp(a, "update") == 0) {       /* the firmware update's screen; update:-1 takes it away */
        ui_update(atoi(b), atoi(c));
    } else if (strcmp(a, "wait") == 0) {
        run((uint32_t)atoi(b));
    } else if (strcmp(a, "shot") == 0) {
        char path[512];
        snprintf(path, sizeof path, "%s/%s.png", out_dir, b);
        run(STEP_MS);
        if (host_display_save_png(path) == 0)
            printf("%s\n", path);
        else
            fprintf(stderr, "cannot write %s\n", path);
    } else if (strcmp(a, "mode") == 0) {
        ui_set_mode(atoi(b));
        run(200);
    } else if (strcmp(a, "held") == 0) {
        struct rig *r = app_rig();
        int key = b[0] - 'A', mode = footswitch_mode_bit(ui_context());
        struct control l = { .key = (uint8_t)key, .modes = (uint8_t)mode, .when = CW_MOMENT, .action = CA_BLOCK,
                             .slot = (int8_t)atoi(c) };
        if (key < 0 || key > 3 || !rig_slot_used(r, l.slot) || control_own_group(r, key, mode, 0, 0) != 0 ||
            preset_control_add(&r->preset.controls, &l) != 0)
            printf("%s refused\n", cmd);
        run(100);
    } else if (strcmp(a, "rig") == 0) {
        const struct rig *r = app_rig();
        unsigned used = 0, on = 0;
        for (int s = 0; s < PRESET_SLOTS; s++)
            if (rig_slot_used(r, s)) {
                used |= 1u << s;
                on |= (unsigned)(r->chain.slot[s].enabled != 0) << s;
            }
        const uint16_t *sc = r->preset.scenes.on;
        printf("rig: scene %d, used %03X, on %03X, scenes %03X %03X %03X %03X, modified %d\n",
               rig_scene_active(r) + 1, used, on, sc[0], sc[1], sc[2], sc[3], r->dirty);
    } else if (strcmp(a, "leds") == 0) {
        char text[160];
        run(STEP_MS);
        host_leds_text(text, sizeof text);
        printf("leds: %s\n", text);
    } else {
        fprintf(stderr, "unknown command %s\n", cmd);
        exit(2);
    }
}

int main(int argc, char **argv)
{
    host_on_delay = delay_audio;
    const char *fw = 0, *out = ".", *hold = 0, *flash_dump = 0;
    int lang = -1, theme = -1;
    int first = argc;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fw") == 0 && i + 1 < argc)
            fw = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(argv[i], "--hold") == 0 && i + 1 < argc)
            hold = argv[++i];
        else if (strcmp(argv[i], "--flash") == 0 && i + 1 < argc)
            flash_dump = argv[++i];
        else if (strcmp(argv[i], "--lang") == 0 && i + 1 < argc)
            lang = atoi(argv[++i]);
        else if (strcmp(argv[i], "--theme") == 0 && i + 1 < argc)
            theme = atoi(argv[++i]);
        else if (strcmp(argv[i], "--crash") == 0 && i + 1 < argc) {
            unsigned v[7] = { 0, 0, SAFETY_NONE, 0, 1, 0, 0 };
            sscanf(argv[++i], "%u,%u,%u,%u,%u,%u,%i", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], (int *)&v[6]);
            struct crash_info c = { .cause = (uint8_t)v[0], .preset = (uint8_t)v[1], .slot = (uint8_t)v[2],
                                    .uptime_s = v[3], .count = (uint8_t)v[4], .in_audio = (uint8_t)v[5],
                                    .pc = 0x0005a1c2u, .detail = 0x00010000u, .editor = v[6] };
            host_crash_set(&c);
        }
        else {
            first = i;
            break;
        }
    }
    if (!fw || host_flash_load_firmware(fw) != 0) {
        fprintf(stderr, "usage: waveod-sim --fw firmware.bin [--out DIR] command...\n");
        return 1;
    }
    if (flash_dump) {                           /* a pedal's whole flash (waveod_studio dump --all) */
        FILE *f = fopen(flash_dump, "rb");
        if (!f || fread(host_flash_image(), 1, 8u << 20, f) != 8u << 20) {
            fprintf(stderr, "cannot read the 8 MB of %s\n", flash_dump);
            return 1;
        }
        fclose(f);
    }
    if (hold)
        host_buttons_set(button(hold), 1);
    app_init();
    if (lang >= 0)
        app_settings()->language = (uint8_t)lang;   /* the UI builds its screens again on the next tick */
    if (theme >= 0)
        app_settings()->theme = (uint8_t)theme;
    run(200);
    if (hold)
        host_buttons_set(button(hold), 0);
    for (int i = first; i < argc; i++)
        command(argv[i], out);
    return 0;
}
