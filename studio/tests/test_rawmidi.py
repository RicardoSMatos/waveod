"""The Linux MIDI transport (usb/rawmidi.py) without a pedal: names, SysEx splitting, partial and failed writes.

    python tests/test_rawmidi.py
"""
import errno
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from waveod_studio.usb.htmidi import PortError  # noqa: E402  (first: on Linux it imports rawmidi itself)
from waveod_studio.usb import rawmidi as R      # noqa: E402

failed = 0


def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond


CARDS = """ 0 [PCH            ]: HDA-Intel - HDA Intel PCH
                      HDA Intel PCH at 0xfbf10000 irq 55
 2 [PRO            ]: USB-Audio - Matribox II PRO
                      Sonicake Matribox II PRO at usb-0000:04:00.3-1, high speed
10 [U20            ]: USB-Audio - USB PHY 2.0
                      Jieli Technology USB PHY 2.0 at usb-0000:00:14.0-3, high speed
"""
check(R.port_names(CARDS, ['/dev/snd/midiC10D0', '/dev/snd/midiC2D0']) ==
      ['Matribox II PRO (hw:2,0)', 'USB PHY 2.0 (hw:10,0)'], 'only the cards with MIDI, by number')
check(R.port_names('', []) == [], 'no card')

A, B = b'\xf0\x7e\x01\xf7', b'\xf0\x21\x25\xf7'
check(R.split_sysex(b'\x90\x40\x7f' + A + b'\xf8' + B) == ([A, B], b''), 'what is not SysEx is dropped')
check(R.split_sysex(A + B[:2]) == ([A], B[:2]), 'a message still arriving is kept')
check(R.split_sysex(B[:2] + B[2:]) == ([B], b''), 'and completed by the next read')
check(R.split_sysex(b'\xf0\x01' + A) == ([A], b''), 'a message cut short does not spoil the next')
check(R.split_sysex(b'\x01\x02') == ([], b''), 'noise does not pile up')
check(R.split_sysex(A[:2] + b'\xf8' + A[2:] + B[:1] + b'\xf8\xfe' + B[1:3]) == ([A], B[:3]),
      'the pedal\'s clock in the middle of a message is taken out')


class Lib:
    """libasound's rawmidi: `answers` are what each write returns"""
    def __init__(self, answers):
        self.answers, self.sent = list(answers), b''

    def snd_rawmidi_write(self, _h, data, _n):
        r = self.answers.pop(0)
        self.sent += data[:max(r, 0)]
        return r

    def snd_rawmidi_drain(self, _h):
        return 0

    def snd_rawmidi_read(self, _h, _buf, _n):
        return -errno.ENODEV


def port(*answers):
    p = R.Port.__new__(R.Port)
    p.lib, p.hin, p.hout, p.partial, p.buf = Lib(answers), 1, 1, b'', bytearray(4)
    return p


pauses = []
R.time = type('Time', (), dict(monotonic=staticmethod(lambda: 0), sleep=staticmethod(pauses.append)))
p = port(4, 4)
p.send(A)
p.gap = 0                                       # as usb/fastupdate.py does for its data
p.send(A)
check(pauses == [R.GAP], 'a pause after a message, none while the fast update sends')
p = port(2, -errno.EAGAIN, 2)
p.send(A)
check(p.lib.sent == A, 'a full buffer: the rest goes after')
for what, call in (('write', lambda: port(-errno.ENODEV).send(A)), ('read', lambda: port().receive())):
    try:
        call()
        check(False, 'pedal gone on a %s' % what)
    except PortError as e:
        check('ENODEV' in str(e), 'pedal gone on a %s: PortError' % what)

check(R.INPUT > 2 * 240 * 19, 'the input buffer holds the longest answer, the preset list')

print('%d failed' % failed)
sys.exit(1 if failed else 0)
