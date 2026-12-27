"""A MIDI CC's actions for one value of it (CW_VALUE), made on the pedal's screens and played, in the PC simulator.

    python tests/test_midi_cc.py [--sim build/host/waveod-sim.exe] [--fw blobs/QME-200_FW_USB_V1.2.2.bin]

What it checks (the model alone is tests/test_controls.c's):
  - from a block's assign screen (src/ui/screens/scr_link.c): a button that sends 0 when let go makes its action and
    does not remove it; the same button again removes it; a CC with an action for one value on the block gets another
    for another value, and only its own value removes it;
  - the CC value card (src/ui/screens/scr_controls.c): a tap takes the value a button was pressed with, not the 0 it
    sent when let go; with the cursor on "+" it is the next action's value, the ones made keep theirs.
"""
import argparse
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import wvbuild                                      # noqa: E402

# preset 01A: its first block (Gate 1, on), the first in the chain: CC 43 switches it without any action
GATE = 1
GATE_OFF = 'cc:43:0 wait:200'
HOME = 'hold:EXIT wait:900'
ASSIGN = 'press:MENU wait:300 tap:176,110 press:CTRL wait:700'                 # Gate 1's assign screen
CC14 = 'press:CTRL wait:700 tap:155,253 wait:700 turn:K1:13 wait:300'          # the screen of MIDI CC 14, from CC 1's
ADD = 'tap:145,70 wait:900'                                                    # its first action
GATE_ON = 'tap:120,137 wait:600 press:EXIT wait:600'                           # ... turns Gate 1 on
SCENE = {1: 'tap:226,22 wait:500 tap:60,80 wait:600 press:EXIT wait:600',      # ... a scene
         2: 'tap:226,22 wait:500 tap:170,80 wait:600 press:EXIT wait:600'}

failed = 0


def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond


class Sim:
    def __init__(self, sim, fw):
        self.sim, self.fw = sim, fw

    def rigs(self, *script):
        """one run from the factory state: (scene, blocks on) at each `rig`"""
        r = subprocess.run([self.sim, '--fw', self.fw] + ' '.join(('wait:3000',) + script).split(),
                           capture_output=True, text=True)
        if r.returncode:
            return []
        return [(int(m[1]), int(m[2], 16)) for m in re.finditer(r'rig: scene (\d+), used \w+, on (\w+)', r.stdout)]

    def gate(self, make, *values):
        """after `make`, whether each value of CC 14 turns Gate 1 on (it is off before each)"""
        got = self.rigs(make, HOME, *('%s cc:14:%d wait:200 rig' % (GATE_OFF, v) for v in values))
        return [bool(on & GATE) for _, on in got]

    def scenes(self, make, *values):
        """after `make`, the scene each value of CC 14 leaves playing"""
        return [n for n, _ in self.rigs(make, HOME, *('cc:14:%d wait:200 rig' % v for v in values))]


def test_from_a_block(s):
    press = 'cc:14:127 wait:300 cc:14:0 wait:300'
    got = s.gate('%s %s' % (ASSIGN, press), 127)
    check(got == [True], 'from a block: a button pressed and let go makes its action (%s)' % got)
    got = s.gate('%s %s %s' % (ASSIGN, press, press), 127)
    check(got == [False], '... pressed again: removed (%s)' % got)

    five = '%s turn:K2:6 wait:400 %s %s %s' % (CC14, ADD, GATE_ON, HOME)       # CC 14 = 5: Gate 1 on
    got = s.gate(five, 5, 9, 127)
    check(got == [True, False, False], 'CC 14 = 5 turns the block on, 9 and 127 do nothing (%s)' % got)
    got = s.gate('%s %s cc:14:9 wait:300 cc:14:0 wait:300' % (five, ASSIGN), 5, 9, 7, 0)
    check(got == [True, True, False, False], 'from the block, 9 beside it: 5 kept, 9 added, not 7 nor 0 (%s)' % got)
    got = s.gate('%s %s cc:14:9 wait:300 cc:14:5 wait:300' % (five, ASSIGN), 5, 9)
    check(got == [False, True], '... then 5 again: only that one removed (%s)' % got)


def test_value_card(s):
    tap = 'tap:240,240 wait:500'
    got = s.scenes('%s cc:14:3 wait:200 cc:14:0 wait:200 %s %s %s' % (CC14, tap, ADD, SCENE[2]), 0, 3)
    check(got == [1, 2], 'a tap on CC value after 3 and its 0: the action is for 3 (%s)' % got)
    got = s.scenes('%s cc:14:0 wait:200 %s %s %s' % (CC14, tap, ADD, SCENE[2]), 3, 0)
    check(got == [1, 2], 'a CC that only sent 0: for 0 (%s)' % got)
    # the first action for 1 (scene 1); the cursor is on "+" then: knob 2 chooses the second's value, 4 (scene 2)
    two = '%s turn:K2:2 wait:400 %s %s turn:K2:5 wait:400 press:MENU wait:900 %s' % (CC14, ADD, SCENE[1], SCENE[2])
    got = s.scenes(two, 4, 1, 2, 4, 127)
    check(got == [2, 1, 1, 2, 2], 'knob 2 on "+": the next action\'s value, the first keeps its own (%s)' % got)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--sim', default=wvbuild.SIM)
    ap.add_argument('--fw', default=os.path.join(ROOT, 'blobs', 'QME-200_FW_USB_V1.2.2.bin'))
    a = ap.parse_args()
    s = Sim(a.sim, a.fw)
    test_from_a_block(s)
    test_value_card(s)
    print('%d failed' % failed)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())