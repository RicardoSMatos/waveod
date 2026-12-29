"""The pedal's USB-MIDI ports on Linux (ALSA rawmidi through ctypes, no packages): list_ports() and Port, the same as
htmidi's winmm ones, which import these on Linux.

The device is opened as hw:CARD,DEV, not through the ALSA sequencer: the sequencer cuts a SysEx into events and a
firmware write through it failed. The port is exclusive, as on Windows, and needs no root: the desktop's user has
/dev/snd (elsewhere, the group audio).
"""
import ctypes
import errno
import glob
import re
import time

from ..i18n import tr
from .htmidi import PortError, _pick

NONBLOCK = 2                                    # SND_RAWMIDI_NONBLOCK: a port in use answers EBUSY, it does not wait
GAP = 0.002                                     # after a message: the bootloader drops one on the heels of another
SEND_S = 2.0
INPUT = 256 * 1024                              # ALSA's own 4 KB is less than one long answer (the preset list): a read
                                                # a few ms late lost part of it, and the request timed out
REAL_TIME = bytes(range(0xF8, 0x100))           # MIDI clock and the like: one byte, also in the middle of a SysEx
_lib = None


def _asound():
    global _lib
    if _lib is None:
        lib = ctypes.CDLL('libasound.so.2')
        vp, size = ctypes.c_void_p, ctypes.c_size_t
        lib.snd_rawmidi_open.argtypes = [ctypes.POINTER(vp), ctypes.POINTER(vp), ctypes.c_char_p, ctypes.c_int]
        lib.snd_rawmidi_read.argtypes = lib.snd_rawmidi_write.argtypes = [vp, vp, size]
        lib.snd_rawmidi_read.restype = lib.snd_rawmidi_write.restype = ctypes.c_ssize_t
        lib.snd_rawmidi_drain.argtypes = lib.snd_rawmidi_close.argtypes = [vp]
        lib.snd_rawmidi_params_sizeof.restype = size
        lib.snd_rawmidi_params_current.argtypes = lib.snd_rawmidi_params.argtypes = [vp, vp]
        lib.snd_rawmidi_params_set_buffer_size.argtypes = [vp, vp, size]
        _lib = lib
    return _lib


def port_names(cards, nodes):
    """'Matribox II PRO (hw:2,0)' for each MIDI device: the text of /proc/asound/cards, the paths /dev/snd/midiC*D*"""
    names = dict(re.findall(r'^ *(\d+) \[.*?\]: (.*)$', cards, re.M))
    found = sorted(tuple(map(int, m.groups())) for m in (re.search(r'midiC(\d+)D(\d+)$', n) for n in nodes) if m)
    return ['%s (hw:%d,%d)' % (names.get(str(c), '?').split(' - ', 1)[-1], c, d) for c, d in found]


def list_ports():
    try:
        with open('/proc/asound/cards', encoding='utf-8', errors='replace') as f:
            cards = f.read()
    except OSError:                             # no sound driver loaded
        return [], []
    names = port_names(cards, glob.glob('/dev/snd/midiC*D*'))
    return names, list(names)                   # a rawmidi device goes both ways


def split_sysex(data):
    """(the whole SysEx messages in `data`, the start of one still arriving); anything else is dropped, also from
    inside a message: the pedal's clock (MIDI > Send clock) comes between any two bytes of an answer"""
    data = data.translate(None, REAL_TIME)
    msgs = re.findall(rb'\xf0[^\xf0\xf7]*\xf7', data)
    rest = data[data.rfind(b'\xf7') + 1:]
    at = rest.rfind(b'\xf0')
    return msgs, rest[at:] if at >= 0 else b''


def _failed(call, code):
    return PortError(tr('py.midi_call_failed', call=call, code=errno.errorcode.get(-code, code)))


class Port:
    """SysEx in/out on the pedal's USB-MIDI port (ALSA rawmidi)"""

    gap = GAP                                   # 0 while the fast update sends its data: waveod needs no pause

    def __init__(self, want=None):
        self.hin = self.hout = None
        names = list_ports()[0]
        self.name = names[_pick(names, want)]
        self.partial = b''
        self.buf = ctypes.create_string_buffer(16384)
        self.lib = _asound()
        hin, hout = ctypes.c_void_p(), ctypes.c_void_p()
        device = re.search(r'\((hw:\d+,\d+)\)$', self.name).group(1)
        r = self.lib.snd_rawmidi_open(ctypes.byref(hin), ctypes.byref(hout), device.encode(), NONBLOCK)
        if r < 0:
            raise _failed('snd_rawmidi_open', r)
        self.hin, self.hout = hin, hout
        params = ctypes.create_string_buffer(self.lib.snd_rawmidi_params_sizeof())
        for call, args in (('snd_rawmidi_params_current', ()), ('snd_rawmidi_params_set_buffer_size', (INPUT,)),
                           ('snd_rawmidi_params', ())):
            r = getattr(self.lib, call)(hin, params, *args)
            if r < 0:
                self.close()
                raise _failed(call, r)

    def send(self, sysex):
        data, until = bytes(sysex), time.monotonic() + SEND_S
        while data:
            n = self.lib.snd_rawmidi_write(self.hout, data, len(data))
            if n > 0:
                data = data[n:]
            elif n in (0, -errno.EAGAIN, -errno.EINTR):     # its buffer is full
                if time.monotonic() > until:
                    raise PortError(tr('py.midi_send_timeout'))
                time.sleep(0.001)
            else:
                raise _failed('snd_rawmidi_write', n)
        r = self.lib.snd_rawmidi_drain(self.hout)           # on the wire before the pause
        if r < 0:
            raise _failed('snd_rawmidi_drain', r)
        if self.gap:
            time.sleep(self.gap)

    def receive(self):
        """complete SysEx messages received so far"""
        while True:
            n = self.lib.snd_rawmidi_read(self.hin, self.buf, len(self.buf))
            if n in (0, -errno.EAGAIN, -errno.EINTR):
                break
            if n < 0:                                       # ENODEV: unplugged, or restarting
                raise _failed('snd_rawmidi_read', n)
            self.partial += self.buf.raw[:n]
        msgs, self.partial = split_sysex(self.partial)
        return msgs

    def close(self):
        for h in (self.hin, self.hout):
            if h:
                self.lib.snd_rawmidi_close(h)
        self.hin = self.hout = None

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.close()
