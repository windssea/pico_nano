"""SDL 蓝牙翻页器全链路回归：扫描→Just Works→正文翻页→WiFi 暂停/恢复→锁屏不唤醒→跨重启持久化→16B 按键配置→忘记设备。
SDL BLE page-turner end-to-end regression: scan -> Just Works -> body turns -> WiFi pause/resume -> sleep no-wake -> restart persistence -> 16B learning -> forget."""
import os
import pathlib
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as folder:
    root = pathlib.Path(folder)
    books = root / 'books'
    books.mkdir()
    (books / 'ble_test.txt').write_text('蓝牙翻页器正文回归测试。' * 400 + '\n', encoding='utf-8')
    state = root / 'state'
    state.mkdir()

    def run_sim(fixture_lines, script):
        assert len(script) < 480, len(script)
        fix = root / 'ble_fixture.txt'
        fix.write_text('\n'.join(fixture_lines) + '\n', encoding='utf-8')
        r = subprocess.run(
            [sys.argv[1], '--library', str(books), '--state-dir', str(state), '--ble-script', str(fix)],
            env=dict(os.environ, SDL_VIDEODRIVER='dummy', PN_SIM_LIBRARY_SCRIPT=script),
            capture_output=True,
            text=True,
            timeout=90,
        )
        assert r.returncode == 0, (r.stdout, r.stderr)
        assert 'used=0 live=0' in r.stdout, r.stdout
        return r.stdout

    devs = [
        'device Free_2 11:22:33:44:3A:7F 1 -48 jw 21:1:vendor 25:2:kbd',
        'device HBTR002-X 22:33:44:55:91:04 1 -61 jw 22:2:vendor',
    ]

    # Run 1: Scan -> Just Works confirm -> body turns -> WiFi pause/resume -> lock screen teardown & no wake -> wake & turn
    out1 = run_sim(
        devs + [
            'notify 21 02', 'notify 21 00',
            'notify 21 02', 'notify 21 00',
            'notify 21 01', 'notify 21 00',
            'wifi_acquire', 'notify 21 02', 'wifi_release', 'notify 21 02', 'notify 21 00',
            'notify 21 02',  # sent while locked -> MUST NOT wake or turn
            'notify 21 02', 'notify 21 00',
        ],
        ','.join([
            'library',
            'settings', 'tap:100:870', 'tap:496:169',
            'tap:340:268', 'tap:340:956', 'tap:340:360', 'tap:480:736',
            'back', 'back', 'enter',
            'ble-step', 'ble-step', 'ble-step', 'ble-step', 'ble-step', 'ble-step',
            'ble-step', 'ble-step', 'ble-step', 'ble-step', 'ble-step',
            'lock', 'ble-step', 'enter', 'ble-step', 'ble-step',
            'back', 'window-close',
        ]),
    )
    assert 'ble_sim req=1026 state=8 wanted=1 active=0' in out1, out1
    assert 'ble_sim wifi_granted live_bt=0 live_wifi=1 state=10' in out1, out1
    assert 'ble_sim step=wifi_release state=8 block=0 live_bt=1 live_wifi=0' in out1, out1
    assert 'ble_sim sleep_ready live_bt=0 state=10' in out1, out1
    assert out1.count('lock_preview wake status=0') == 1, out1
    turns1 = [ln for ln in out1.splitlines() if 'library_turn pointer=0 ble=1 status=0' in ln]
    assert len(turns1) == 5, (len(turns1), out1)
    assert (state / 'ble_peers.a').exists() or (state / 'ble_peers.b').exists(), list(state.iterdir())

    # Run 2: Restart with persisted ble_peers -> reconnect -> 16 B key learning wizard -> save ble_maps0
    out2 = run_sim(
        devs + [
            'tick 400',
            'notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 01',
            'tick 150',
            'notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 01',
            'tick 150',
            'notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 02',
            'tick 150',
            'notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 02',
            'tick 150',
            'notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 02',
        ],
        ','.join([
            'library',
            'settings', 'tap:100:870', 'tap:496:169',
            # 进入设置会自动回连，先断开再手动连回。/ Settings reconnects the bond; exercise explicit disconnect and reconnect.
            'tap:130:858', 'tap:130:858', 'tap:340:858',
            'ble-step', 'ble-step', 'ble-step', 'ble-step',
            'ble-step', 'ble-step', 'ble-step', 'ble-step',
            'tap:500:886', 'ble-step', 'ble-step', 'tap:500:886',
            'back', 'back', 'window-close',
        ]),
    )
    assert 'ble_sim req=1008 state=2' in out2 and 'ble_sim req=1008 state=8' in out2, out2
    assert 'ble_sim req=1029 state=8' in out2, out2
    assert 'ble_sim reader_action=' not in out2, out2  # Review test-press NEVER emits real reader action
    assert (state / 'ble_maps0.a').exists() or (state / 'ble_maps0.b').exists(), list(state.iterdir())

    # Run 3: Restart with persisted ble_peers + ble_maps0 -> enter reading body (auto-reconnects) -> 16 B learned frame turns page -> forget device
    out3 = run_sim(
        devs + [
            'notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 02',
            'notify 21 10 20 30 40 50 60 70 80 90 A0 B0 C0 D0 E0 F0 02',
        ],
        ','.join([
            'library', 'enter', 'tools', 'tap:200:880', 'ble-step',
            'tap:200:880', 'back', 'ble-step', 'back',
            'settings', 'tap:100:870', 'tap:496:169',
            'tap:550:858', 'tap:480:692',
            'back', 'back', 'window-close',
        ]),
    )
    turns3 = [ln for ln in out3.splitlines() if 'library_turn pointer=0 ble=1 status=0' in ln]
    assert len(turns3) == 1, (len(turns3), out3)
    assert 'ble_sim req=1002 state=0 wanted=0' in out3, out3
    assert 'ble_sim req=1002 state=8 wanted=1 active=0' in out3, out3
    assert 'ble_sim req=1011 state=2' in out3, out3
    assert not (state / 'gestures.a').exists() and not (state / 'gestures.b').exists(), list(state.iterdir())

print('ble_turner_window: scan, Just Works, body turns, WiFi pause/resume, sleep teardown & no-wake, cross-restart 16B learning & forget passed')
