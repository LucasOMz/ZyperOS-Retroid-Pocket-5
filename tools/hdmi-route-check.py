#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run device_display against a fake sysfs, never against the host's DRM."""
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def main():
    source = (ROOT / 'sd/rg35xxsp/device.sh').read_text()
    with tempfile.TemporaryDirectory(prefix='zyperos-hdmi-route-') as tmp:
        root = Path(tmp)
        hdmi = root / 'drm/card1-HDMI-A-1'
        panel = root / 'drm/card1-DSI-1'
        hdmi.mkdir(parents=True)
        panel.mkdir()
        modes = hdmi / 'modes'
        light = root / 'backlight'
        script = root / 'device.sh'
        # The kernel handles writes to status specially. Model those writes
        # without changing any route decision or reading from the real sysfs.
        replacements = {
            '/sys/class/drm': str(root / 'drm'),
            '/sys/class/backlight/backlight/bl_power': str(light),
            'echo detect > "$hdmi/status"': ':',
            'echo off > "$hdmi/status"': 'echo disconnected > "$hdmi/status"',
            'echo "$want" > "$panel/status"': (
                'printf "%s\\n" "$(if [ "$want" = on ]; then echo connected; '
                'else echo disconnected; fi)" > "$panel/status"'),
            # A failing or unacknowledged backlight write, without touching
            # any real backlight. The original command is still run in all
            # ordinary cases.
            'echo "$light" > "$BL_POWER"': (
                '(case "$BL_WRITE" in fail) echo "$light" > "$BL_POWER/failed" ;; '
                'ignore) : ;; empty) : > "$BL_POWER" ;; '
                '*) echo "$light" > "$BL_POWER" ;; esac)'),
        }
        for before, after in replacements.items():
            assert before in source, before
            source = source.replace(before, after)
        script.write_text(source)
        fails = 0
        scenarios = [
            ('unplugged', 'disconnected', '1024x768\n', 'disconnected', 'on'),
            ('no modes file', 'connected', None, 'connected', 'on'),
            ('empty mode list', 'connected', '', 'connected', 'on'),
            ('blank mode line', 'connected', '\n', 'connected', 'on'),
            ('whitespace mode line', 'connected', ' \t\r\n', 'disconnected', 'on'),
            ('incomplete mode line', 'connected', '1024x768', 'connected', 'on'),
            ('lost modes on TV', 'connected', '', 'disconnected', 'on'),
            ('valid modes without EDID', 'connected', '1024x768\n', 'connected', 'off'),
            ('valid modes', 'connected', '1920x1080\n1280x720\n', 'connected', 'off'),
            ('unknown status', 'unknown', '1024x768\n', 'disconnected', 'on'),
        ]
        def check(name, status, mode, old, expected, initial_light=None,
                  write='normal', success=True, light_missing=False, ask='', dark=False):
            nonlocal fails
            (hdmi / 'status').write_text(status + '\n')
            (panel / 'status').write_text(old + '\n')
            initial = initial_light or ('0' if old == 'connected' else '4')
            if light_missing:
                light.unlink(missing_ok=True)
            else:
                light.write_text(initial + '\n')
            if mode is None:
                modes.unlink(missing_ok=True)
            else:
                modes.write_text(mode)
            cmd = ['sh', '-c', '. "$1"; LOG="$2"; BL_WRITE="$3"; '
                   'DISPLAY_ROUTE=previous; device_display $4; rc=$?; '
                   'printf "%s" "$DISPLAY_ROUTE"; exit "$rc"',
                   'sh', str(script), str(root / 'log'), write, ask]
            result = subprocess.run(cmd, capture_output=True, text=True)
            want_panel = 'connected' if expected == 'on' else 'disconnected'
            want_light = ('0' if expected == 'on' else '4') if success else initial
            if not success and write == 'empty':
                want_light = ''
            actual_light = light.read_text().strip() if light.exists() else None
            if dark:
                want_light = initial
            if light_missing:   # sysfs makes no file for a write, this folder does
                want_light = actual_light if ask else None
            want_route = expected if success else 'previous'
            ok = ((result.returncode == 0) == success
                  and result.stdout == want_route
                  and (panel / 'status').read_text().strip() == want_panel
                  and (ask != 'panel' or (hdmi / 'status').read_text().strip() == 'disconnected')
                  and actual_light == want_light)
            print(f'  {"ok" if ok else "FAIL"} {name}: rc={result.returncode}, '
                  f'route={result.stdout or "(none)"}, light={actual_light!r}; '
                  f'expected {want_route}, {want_light!r}')
            if not ok:
                fails += 1

        for args in scenarios:
            check(*args)

        # Connector state alone does not say whether its light has followed.
        check('panel connected, light still off', 'disconnected', None,
              'connected', 'on', initial_light='4')
        check('TV selected, panel light still on', 'connected', '1024x768\n',
              'disconnected', 'off', initial_light='0')
        # A failure must leave the last confirmed route alone, even when
        # the connector itself already changed as requested.
        check('failed light-on write', 'disconnected', None,
              'disconnected', 'on', write='fail', success=False)
        check('failed light-off write', 'connected', '1024x768\n',
              'connected', 'off', write='fail', success=False)
        check('failed repair of stale light', 'disconnected', None,
              'connected', 'on', initial_light='4', write='fail', success=False)
        check('unacknowledged light-on write', 'disconnected', None,
              'connected', 'on', initial_light='4', write='ignore', success=False)
        check('unacknowledged light-off write', 'connected', '1024x768\n',
              'disconnected', 'off', initial_light='0', write='ignore', success=False)
        check('empty readback after write', 'disconnected', None,
              'connected', 'on', initial_light='4', write='empty', success=False)
        check('no readable light state', 'disconnected', None,
              'connected', 'on', light_missing=True, success=False)
        # The way back where a plug could not be settled: the TV left out, the
        # panel on, its light asked for and no reason to end
        check('back to the panel, the TV still there', 'connected', '1024x768\n',
              'disconnected', 'on', ask='panel')
        check('back to the panel, its light not written', 'connected', '1024x768\n',
              'disconnected', 'on', write='fail', ask='panel', dark=True)
        check('back to the panel, no light to read', 'connected', '1024x768\n',
              'disconnected', 'on', light_missing=True, ask='panel')
        loop = (ROOT / 'sd/zyperos/launch.sh').read_text()
        if 'device_display || device_display panel || display_ok=0' not in loop:
            print('  FAIL launch.sh goes back to the panel before it ends the boot')
            fails += 1
        return int(fails != 0)

if __name__ == '__main__':
    raise SystemExit(main())
