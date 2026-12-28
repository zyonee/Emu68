#!/usr/bin/env python3
"""Exercise the actual Paula CMake module without firmware or cross tools."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
STANDARD = {'PAULA_SAMPLE_HISTORY=1', 'PAULA_EARLY_PREFETCH=1', 'PAULA_DMA_BLOCK_QUEUE=1'}

with tempfile.TemporaryDirectory() as temp:
    work = Path(temp)
    (work / 'CMakeLists.txt').write_text('''cmake_minimum_required(VERSION 3.14)
project(PaulaConfigTest NONE)
set(TARGET raspi64 CACHE STRING "target")
set(VARIANT pistorm CACHE STRING "variant")
include("${PAULA_MODULE}")
get_directory_property(defs COMPILE_DEFINITIONS)
file(WRITE "${CMAKE_BINARY_DIR}/result" "${defs}\\n${TARGET_FILES}\\n")
''')
    count = [0]
    def configure(name, options, success=True):
        count[0] += 1
        build = work / name
        result = subprocess.run(['cmake', '-S', str(work), '-B', str(build),
                                 f'-DPAULA_MODULE={ROOT / "cmake/paula.cmake"}',
                                 *[f'-D{k}={v}' for k, v in options.items()]],
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        assert (result.returncode == 0) == success, result.stdout
        if not success:
            return set(), set(), result.stdout
        defs, sources = (build / 'result').read_text().splitlines()
        return set(defs.split(';')) - {''}, set(sources.split(';')) - {''}, result.stdout

    defs, sources, _ = configure('off', {})
    assert not defs and not sources
    defs, sources, _ = configure('cm5_off', {'TARGET': 'bcm2712'})
    assert not defs and not sources
    for flag in ('PAULA_CAPTURE', 'PAULA_HDMI_TEST'):
        _, _, log = configure('cm5_' + flag, {'TARGET': 'bcm2712', flag: 'ON'}, False)
        assert 'requires raspi64 / pistorm' in log
    defs, sources, _ = configure('cm5_probe', {'TARGET': 'bcm2712', 'CM5_HDMI_PROBE': 'ON'})
    assert defs == {'CM5_HDMI_PROBE=1'}
    assert sources == {'src/bcm2712/hdmi_audio_probe.c'}
    configure('cm4_probe', {'CM5_HDMI_PROBE': 'ON'}, False)
    configure('cm5_probe_classic', {'TARGET': 'bcm2712', 'VARIANT': 'pistorm-classic',
                                    'CM5_HDMI_PROBE': 'ON'}, False)
    configure('cm5_probe_diag', {'TARGET': 'bcm2712', 'CM5_HDMI_PROBE': 'ON',
                                 'PAULA_DIAGNOSTICS': 'ON'}, False)
    defs, sources, _ = configure('cm5_tone', {'TARGET': 'bcm2712', 'CM5_HDMI_TONE': 'ON'})
    assert defs == {'CM5_HDMI_TONE=1'}
    assert sources == {'src/bcm2712/hdmi_audio_tone.c', 'src/bcm2712/hdmi_audio_pcm.c'}
    configure('cm4_tone', {'CM5_HDMI_TONE': 'ON'}, False)
    configure('cm5_tone_probe', {'TARGET': 'bcm2712', 'CM5_HDMI_TONE': 'ON',
                                 'CM5_HDMI_PROBE': 'ON'}, False)
    configure('cm5_tone_diag', {'TARGET': 'bcm2712', 'CM5_HDMI_TONE': 'ON',
                                'PAULA_DIAGNOSTICS': 'ON'}, False)
    defs, sources, _ = configure('cm5_boot_trace', {'TARGET': 'bcm2712', 'CM5_BOOT_TRACE': 'ON'})
    assert defs == {'CM5_BOOT_TRACE=1'} and not sources
    configure('cm4_boot_trace', {'CM5_BOOT_TRACE': 'ON'}, False)
    configure('cm5_boot_trace_classic', {'TARGET': 'bcm2712', 'VARIANT': 'pistorm-classic',
                                        'CM5_BOOT_TRACE': 'ON'}, False)
    for flag in ('CM5_HDMI_PROBE', 'CM5_HDMI_TONE', 'PAULA_DIAGNOSTICS'):
        configure('trace_' + flag, {'TARGET': 'bcm2712', 'CM5_BOOT_TRACE': 'ON', flag: 'ON'}, False)
    defs, sources, _ = configure('cm5_pcm', {'TARGET': 'bcm2712', 'CM5_HDMI_PCM_TEST': 'ON'})
    assert defs == {'CM5_HDMI_PCM_TEST=1'}
    assert sources == {'src/bcm2712/hdmi_audio_tone.c', 'src/bcm2712/hdmi_audio_pcm.c'}
    configure('cm4_pcm', {'CM5_HDMI_PCM_TEST': 'ON'}, False)
    configure('cm5_pcm_classic', {'TARGET': 'bcm2712', 'VARIANT': 'pistorm-classic',
                                   'CM5_HDMI_PCM_TEST': 'ON'}, False)
    for flag in ('CM5_HDMI_PROBE', 'CM5_HDMI_TONE', 'CM5_BOOT_TRACE', 'PAULA_DIAGNOSTICS'):
        configure('pcm_' + flag, {'TARGET': 'bcm2712', 'CM5_HDMI_PCM_TEST': 'ON', flag: 'ON'}, False)
    defs, sources, _ = configure('cm5_pcm', {'TARGET': 'bcm2712', 'CM5_HDMI_PCM_TEST': 'OFF'})
    assert not defs and not sources
    defs, sources, _ = configure('cm5_runtime', {'TARGET': 'bcm2712', 'CM5_HDMI_RUNTIME_TEST': 'ON'})
    assert defs == {'CM5_HDMI_RUNTIME_TEST=1'}
    assert sources == {'src/bcm2712/hdmi_audio_runtime.c', 'src/bcm2712/hdmi_audio_pcm.c'}
    configure('cm4_runtime', {'CM5_HDMI_RUNTIME_TEST': 'ON'}, False)
    configure('cm5_runtime_classic', {'TARGET': 'bcm2712', 'VARIANT': 'pistorm-classic',
                                       'CM5_HDMI_RUNTIME_TEST': 'ON'}, False)
    for flag in ('CM5_HDMI_PROBE', 'CM5_HDMI_TONE', 'CM5_HDMI_PCM_TEST',
                 'CM5_BOOT_TRACE', 'PAULA_DIAGNOSTICS'):
        configure('runtime_' + flag, {'TARGET': 'bcm2712', 'CM5_HDMI_RUNTIME_TEST': 'ON',
                                      flag: 'ON'}, False)
    defs, sources, _ = configure('cm5_runtime', {'TARGET': 'bcm2712', 'CM5_HDMI_RUNTIME_TEST': 'OFF'})
    assert not defs and not sources
    d1 = {'TARGET': 'bcm2712', 'CM5_PAULA_CAPTURE_TEST': 'ON'}
    defs, sources, _ = configure('cm5_capture_test', d1)
    assert defs == {'CM5_PAULA_CAPTURE_TEST=1', 'PAULA_CAPTURE=1', 'PAULA_DIAGNOSTICS=1'}
    assert sources == {'src/raspi/paula/paula_mirror.c', 'src/raspi/paula/paula_probe.c'}
    configure('cm4_capture_test', dict(d1, TARGET='raspi64'), False)
    configure('classic_capture_test', dict(d1, VARIANT='pistorm-classic'), False)
    for flag in ('CM5_HDMI_PROBE','CM5_HDMI_TONE','CM5_HDMI_PCM_TEST',
                 'CM5_HDMI_RUNTIME_TEST','CM5_BOOT_TRACE','PAULA_CAPTURE',
                 'PAULA_HDMI','PAULA_DIAGNOSTICS','PAULA_HDMI_TEST',
                 'PAULA_SAMPLE_AUDIT','PAULA_PCM_CAPTURE','PAULA_PROFILE'):
        configure('d1_' + flag, dict(d1, **{flag:'ON'}), False)
    d2 = {'TARGET': 'bcm2712', 'CM5_PAULA_CACHE_TEST': 'ON'}
    defs, sources, _ = configure('cm5_cache_test', d2)
    assert defs == {'CM5_PAULA_CACHE_TEST=1', 'CM5_PAULA_CAPTURE_TEST=1', 'PAULA_CAPTURE=1', 'PAULA_DIAGNOSTICS=1'}
    assert sources == {'src/raspi/paula/paula_mirror.c', 'src/raspi/paula/paula_probe.c'}
    configure('cm4_cache_test', dict(d2, TARGET='raspi64'), False)
    configure('classic_cache_test', dict(d2, VARIANT='pistorm-classic'), False)
    for flag in ('CM5_PAULA_CAPTURE_TEST','CM5_HDMI_PROBE','CM5_HDMI_TONE',
                 'CM5_HDMI_PCM_TEST','CM5_HDMI_RUNTIME_TEST','CM5_BOOT_TRACE',
                 'PAULA_CAPTURE','PAULA_HDMI','PAULA_DIAGNOSTICS','PAULA_HDMI_TEST',
                 'PAULA_SAMPLE_AUDIT','PAULA_PCM_CAPTURE','PAULA_PROFILE'):
        configure('d2_' + flag, dict(d2, **{flag:'ON'}), False)
    defs, sources, _ = configure('cm5_cache_test', dict(d2, CM5_PAULA_CACHE_TEST='OFF'))
    assert not defs and not sources
    defs, sources, _ = configure('cm5_capture_test', dict(d1, CM5_PAULA_CAPTURE_TEST='OFF'))
    assert not defs and not sources
    live = {'TARGET': 'bcm2712', 'PAULA_HDMI': 'ON'}
    defs, sources, _ = configure('cm5_live', live)
    assert defs == STANDARD | {'PAULA_CAPTURE=1', 'PAULA_HDMI=1', 'CM5_PAULA_HDMI=1', 'PAULA_HDMI_PORT=0',
                              'CM5_PAULA_PPC_EXPERIMENTAL=1'}
    assert sources == {'src/bcm2712/hdmi_audio_live.c', 'src/bcm2712/hdmi_audio_pcm.c',
        'src/bcm2712/hdmi_audio_runtime.c', 'src/raspi/paula/paula.cpp',
        'src/raspi/paula/paula_live.cpp', 'src/raspi/paula/paula_boot.c',
        'src/raspi/paula/paula_mirror.c', 'src/raspi/paula/paula_probe.c'}
    cm5_live_defs, cm5_live_sources = defs, sources
    cm5_diag_defs = cm5_live_defs - {'CM5_PAULA_PPC_EXPERIMENTAL=1'}
    configure('cm5_live_classic', dict(live, VARIANT='pistorm-classic'), False)
    configure('cm5_live_port1', dict(live, PAULA_HDMI_PORT='1'), False)
    configure('cm5_live_audit', dict(live, PAULA_DIAGNOSTICS='ON', PAULA_SAMPLE_AUDIT='ON'), False)
    configure('cm5_live_cm4_test', dict(live, PAULA_HDMI_TEST='ON'), False)
    developer_flags = ('CM5_HDMI_PROBE', 'CM5_HDMI_TONE', 'CM5_HDMI_PCM_TEST',
                       'CM5_HDMI_RUNTIME_TEST', 'CM5_BOOT_TRACE',
                       'CM5_PAULA_CAPTURE_TEST', 'CM5_PAULA_CACHE_TEST')
    for flag in developer_flags:
        configure('cm5_live_conflict_' + flag, dict(live, **{flag: 'ON'}), False)
    defs, sources, _ = configure('cm5_live_profile_pcm', dict(live, PAULA_DIAGNOSTICS='ON',
        PAULA_PCM_CAPTURE='ON', PAULA_PROFILE='ON'))
    assert defs == cm5_diag_defs | {'PAULA_DIAGNOSTICS=1', 'PAULA_PCM_CAPTURE=1', 'PAULA_PROFILE=1'}
    assert sources == cm5_live_sources
    # Reuse the developer build cache, just as when switching to the RC.
    defs, sources, _ = configure('cm5_live_profile_pcm', dict(live,
        PAULA_DIAGNOSTICS='OFF', PAULA_PCM_CAPTURE='OFF', PAULA_PROFILE='OFF'))
    assert (defs, sources) == (cm5_live_defs, cm5_live_sources)
    defs, sources, _ = configure('cm5_live_profile_pcm', {'PAULA_HDMI': 'OFF'})
    assert not defs and not sources
    defs, sources, _ = configure('cm5_live_profile_pcm', {'PAULA_HDMI': 'ON'})
    assert (defs, sources) == (cm5_live_defs, cm5_live_sources)
    # P7 automatically selects the existing hardware-tested path only for
    # non-diagnostic BCM2712 live builds, even in a stale developer cache.
    defs, sources, _ = configure('cm5_profile', dict(live, PAULA_PROFILE='ON'))
    assert (defs, sources) == (cm5_live_defs | {'PAULA_PROFILE=1'}, cm5_live_sources)
    defs, sources, _ = configure('cm5_diag', dict(live, PAULA_DIAGNOSTICS='ON'))
    assert (defs, sources) == (cm5_diag_defs | {'PAULA_DIAGNOSTICS=1'}, cm5_live_sources)
    for value in ('ON', 'OFF'):
        old = {'CM5_PAULA_PPC_EXPERIMENTAL': value}
        defs, sources, log = configure('cm5_legacy', dict(live, **old))
        assert (defs, sources) == (cm5_live_defs, cm5_live_sources)
        assert 'Retired Paula CMake settings ignored' in log
        assert 'CM5_PAULA_PPC_EXPERIMENTAL' in log
        defs, sources, _ = configure('cm5_legacy', {'PAULA_DIAGNOSTICS': 'ON'})
        assert (defs, sources) == (cm5_diag_defs | {'PAULA_DIAGNOSTICS=1'}, cm5_live_sources)
        defs, sources, _ = configure('cm5_legacy', {'PAULA_DIAGNOSTICS': 'OFF', 'PAULA_HDMI': 'OFF'})
        assert not defs and not sources
        defs, sources, _ = configure('cm5_legacy', {'PAULA_HDMI': 'ON'})
        assert (defs, sources) == (cm5_live_defs, cm5_live_sources)
        # Changing targets with a legacy option cannot inject CM5 code.
        defs, sources, _ = configure('cm4_legacy', dict(old, TARGET='raspi64', PAULA_HDMI='ON'))
        assert 'CM5_PAULA_PPC_EXPERIMENTAL=1' not in defs
        assert not any(src.startswith('src/bcm2712/') for src in sources)
        for flag in developer_flags:
            defs, sources, _ = configure('cm5_legacy_' + flag, dict(old, TARGET='bcm2712', **{flag:'ON'}))
            assert 'CM5_PAULA_PPC_EXPERIMENTAL=1' not in defs
            configure('cm5_legacy_conflict_' + flag, dict(live, **old, **{flag:'ON'}), False)
        configure('cm5_legacy_audit', dict(live, **old, PAULA_DIAGNOSTICS='ON',
                  PAULA_SAMPLE_AUDIT='ON'), False)
        configure('cm5_legacy_classic', dict(live, **old, VARIANT='pistorm-classic'), False)
    normal, sources, _ = configure('normal', {'PAULA_HDMI': 'ON'})
    assert STANDARD <= normal and {'PAULA_CAPTURE=1', 'PAULA_HDMI=1'} <= normal
    assert not {'PAULA_DIAGNOSTICS=1', 'PAULA_PROFILE=1', 'PAULA_HDMI_TEST=1'} & normal
    assert {'src/raspi/paula/paula.cpp', 'src/raspi/paula/paula_live.cpp',
            'src/raspi/paula/paula_boot.c', 'src/raspi/paula/paula_mirror.c',
            'src/raspi/paula/paula_probe.c', 'src/raspi/hdmi_cm4_test.c'} == sources
    for value in ('ON', 'OFF'):
        defs, legacy_sources, _ = configure('cm4_legacy', {'TARGET': 'raspi64',
            'PAULA_HDMI': 'ON', 'CM5_PAULA_PPC_EXPERIMENTAL': value})
        assert (defs, legacy_sources) == (normal, sources)
    stale, stale_sources, log = configure('stale', {'PAULA_HDMI': 'ON',
        'PAULA_SAMPLE_HISTORY': 'OFF', 'PAULA_EARLY_PREFETCH': 'OFF',
        'PAULA_DMA_BLOCK_QUEUE': 'OFF', 'PAULA_DMA_SYNC': 'ON',
        'PAULA_AUDIO_CORE': '3', 'PAULA_REPLAY_LATENCY_MS': '2', 'PAULA_DEFAULT_BLEP': 'ON'})
    assert stale == normal and stale_sources == sources and 'Retired Paula CMake settings ignored' in log
    capture, sources, _ = configure('capture', {'PAULA_CAPTURE': 'ON'})
    assert capture == {'PAULA_CAPTURE=1'} and len(sources) == 2
    tone, sources, _ = configure('tone', {'PAULA_HDMI_TEST': 'ON'})
    assert 'PAULA_HDMI_TEST=1' in tone and not (STANDARD & tone) and sources == {'src/raspi/hdmi_cm4_test.c'}
    for name, flag in [('audit', 'PAULA_SAMPLE_AUDIT'), ('pcm', 'PAULA_PCM_CAPTURE'), ('profile', 'PAULA_PROFILE')]:
        defs, _, _ = configure(name, {'PAULA_HDMI': 'ON', 'PAULA_DIAGNOSTICS': 'ON', flag: 'ON'})
        assert normal | {'PAULA_DIAGNOSTICS=1', flag + '=1'} == defs
        configure(name + '_no_hdmi', {flag: 'ON'}, False)
    configure('audit_pcm', {'PAULA_HDMI': 'ON', 'PAULA_DIAGNOSTICS': 'ON',
                            'PAULA_SAMPLE_AUDIT': 'ON', 'PAULA_PCM_CAPTURE': 'ON'}, False)
    configure('classic', {'PAULA_HDMI': 'ON', 'VARIANT': 'pistorm-classic'}, False)
    configure('wrong_target', {'PAULA_HDMI': 'ON', 'TARGET': 'virt'}, False)
    configure('bad_port', {'PAULA_HDMI': 'ON', 'PAULA_HDMI_PORT': '2'}, False)
    profile, profile_sources, _ = configure('profile_only', {'PAULA_HDMI': 'ON', 'PAULA_PROFILE': 'ON'})
    assert profile == normal | {'PAULA_PROFILE=1'}
    diag, diag_sources, _ = configure('diagnostic_only', {'PAULA_HDMI': 'ON', 'PAULA_DIAGNOSTICS': 'ON'})
    assert diag == normal | {'PAULA_DIAGNOSTICS=1'} and diag_sources == profile_sources
    capture_diag, _, _ = configure('capture_diagnostic', {'PAULA_CAPTURE': 'ON', 'PAULA_DIAGNOSTICS': 'ON'})
    assert capture_diag == {'PAULA_CAPTURE=1', 'PAULA_DIAGNOSTICS=1'}
    configure('pcm_no_diagnostics', {'PAULA_HDMI': 'ON', 'PAULA_PCM_CAPTURE': 'ON'}, False)
    configure('audit_no_diagnostics', {'PAULA_HDMI': 'ON', 'PAULA_SAMPLE_AUDIT': 'ON'}, False)
    print(f'{count[0]} CMake configurations passed: normal, off, stale cache, developer modes and invalid combinations')
