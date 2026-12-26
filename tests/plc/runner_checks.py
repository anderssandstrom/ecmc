#!/usr/bin/env python3
"""Standalone PLC runner: examples, validation, sequencing, isolation and timeout."""
# Expectation basis: DOC: runner syntax/isolation; INFERRED: validation; COMPAT: formatting.
# Rationale, sources and open questions: ../EXPECTATIONS.md
from pathlib import Path
import subprocess
import sys
import tempfile

binary = str(Path(sys.argv[1]).resolve())
examples = Path(__file__).resolve().parents[2] / 'tools' / 'plc-test' / 'examples'
result = subprocess.run([binary, '--suite', str(examples / 'smoke.suite')],
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                        universal_newlines=True, timeout=30)
assert result.returncode == 0, result.stdout + result.stderr
assert '3/3 passed' in result.stdout, result.stdout
result = subprocess.run([binary, '--suite', str(examples / 'libraries.suite')],
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                        universal_newlines=True, timeout=30)
assert result.returncode == 0, result.stdout + result.stderr
assert '2/2 passed' in result.stdout, result.stdout
result = subprocess.run([binary, '--suite', str(examples / 'motion.suite')],
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                        universal_newlines=True, timeout=30)
assert result.returncode == 0, result.stdout + result.stderr
assert '1/1 passed' in result.stdout, result.stdout

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)

    def run(suite, code='global.x := global.x + 1;', timeout=5):
        (root / 'logic.plc').write_text(code)
        (root / 'test.suite').write_text(suite)
        return subprocess.run([binary, '--suite', str(root / 'test.suite'),
                               '--timeout', str(timeout)],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              universal_newlines=True, timeout=timeout + 5)

    def case(body, name='check'):
        return 'case ' + name + '\n' + body + '\nend\n'

    setup = 'var global.x 0\nplc logic.plc\nrun 1\n'
    # An assertion failure must not stop subsequent cases or contaminate them.
    result = run(case(setup + 'expect global.x 2', 'fails') +
                 case(setup + 'expect global.x 1', 'fresh'))
    assert result.returncode == 1, result
    assert 'expected 2, actual 1' in result.stdout, result.stdout
    assert '[PASS] fresh' in result.stdout, result.stdout

    for code in ('global.x := ;', 'global.x := mc_home(1, 1, 1, 1, 1, 1, 1);',
                 'global.x := ds_push_asyn(0);', 'global.x := global.typo;'):
        result = run(case(setup + 'expect global.x 1'), code)
        assert result.returncode == 1, result
        assert 'compile failed' in result.stdout, result.stdout

    for body in ('var global.x 0\nrun 1', setup + 'expect global.typo 1',
                 setup + 'expect global.x 1 -1', 'var global.x nan',
                 'storage 0 -1 0', 'storage 0 4 3', 'run 0',
                 'var global.x 0\nvar global.x 1', setup + 'bogus',
                 'plc logic.plc', 'ec_memmap 0 2', 'ec_time 0 0 0 1000 0',
                 'ec\nec_memmap -1 2', 'ec\nec_memmap 0 0', 'ec\nec',
                 'ec\nec_time -1 0 0 1000 0', 'ec\nec_time 0 0 0 0 0',
                 'lut 16 absent.lut', 'lut 0 absent.lut', 'axis 0 virtual',
                 'axis 1 real', 'axis 1 virtual\naxis 1 virtual',
                 'period 0', 'period nan', 'axis 1 virtual\nperiod 0.002',
                 'feedback 1 follow', 'axis 1 virtual\nfeedback 1 nan',
                 setup + 'step 1', setup + 'expect_axis 1 busy 0',
                 'axis 1 virtual\n' + setup + 'expect_axis 1 typo 0',
                 'axis_commands 1 1 0', 'limit_switches 1 1 1', 'soft_limits 1 -1 1',
                 'axis 1 virtual\naxis_commands 1 2 0',
                 'axis 1 virtual\nlimit_switches 1 1 0.5',
                 'axis 1 virtual\nsoft_limits 1 1 -1',
                 'axis 1 virtual\nsoft_limits 1 0 0',
                 'axis 1 virtual\nsoft_limits 1 -1 nan'):
        result = run(case(body))
        assert result.returncode == 1, (body, result.stdout, result.stderr)

    (root / 'malformed.lut').write_text('bad table\n')
    (root / 'unsorted.lut').write_text('0 0\n10 10\n5 5\n')
    for filename in ('malformed.lut', 'unsorted.lut'):
        result = run(case('lut 0 ' + filename + '\n' + setup + 'expect global.x 1'))
        assert result.returncode == 1, result.stdout + result.stderr
        assert 'LUT load failed' in result.stdout, result.stdout

    result = run(case(setup + 'expect global.x 0.3 1e-12'),
                 'global.x := 0.1 + 0.2;')
    assert result.returncode == 0, result.stdout + result.stderr
    result = run(case(setup + 'expect global.x 0'), 'global.x := sqrt(-1);')
    assert result.returncode == 1, result.stdout + result.stderr

    result = run(case('var global.x 0\nvector static.history 3 2\nplc logic.plc\n'
                      'run 1\nexpect global.x 7\nrun 2\nexpect global.x 9'),
                 'static.history[0] += 1; global.x := sum(static.history);')
    assert result.returncode == 0, result.stdout + result.stderr

    result = run(case(setup + 'expect global.x 6'),
                 'var v[3] := {1,2,3}; global.x := sum(v);')
    assert result.returncode == 0, result.stdout + result.stderr

    # Execute the real fixture bodies using the offline ExprTk runner.
    # VAR preprocessing and initial storage registration are separately tested
    # by test_plc_loading.py; this runner accepts already resolved symbols.
    fixtures = Path(__file__).resolve().parents[1] / 'integration' / 'plc_vectors'
    import re

    def fixture_body(filename, aliases):
        source = (fixtures / filename).read_text()
        body = source.split('END_VAR', 1)[1]
        return re.sub(r'\b[A-Za-z_][A-Za-z0-9_]*\b',
                      lambda m: aliases.get(m.group(), m.group()), body)

    aliases = {'gain': 'static.gain', 'offset': 'global.offset',
               'counter': 'static.counter', 'result': 'static.result'}
    writer = fixture_body('initialized_writer.plc',
                          dict(aliases, weights='static.weights', buffer='global.buffer'))
    registration = ('var static.gain 2\nvar global.offset 10\n'
                    'var static.counter 0\nvar static.result 0\n'
                    'vector static.weights 3 0\nvector global.buffer 3 5\n')
    # The runner supports scalar fill only. Seed the list once in a
    # separate expression prefix guarded by the persistent scan counter.
    writer = ('if (static.counter == 0) { static.weights[0] := 1; '
              'static.weights[1] := 2; static.weights[2] := 3; };\n' + writer)
    checks = ('plc logic.plc\nrun 1\nexpect static.result 22\n'
              'expect static.counter 1\nrun 9999\n'
              'expect static.result 22\nexpect static.counter 10000')
    result = run(case(registration + checks, 'initialized_fixture'), writer, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr

    legacy = fixture_body('legacy_aliases.plc', dict(aliases, N='3'))
    legacy = legacy.replace('${SELF}.firstscan', '(static.counter == 0)')
    registration = ('var static.gain 0\nvar global.offset 0\n'
                    'var static.counter 0\nvar static.result 0\n')
    result = run(case(registration + checks, 'legacy_fixture'), legacy, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr

    # Compare identical per-scan work, excluding compile and process startup.
    # Report timings rather than enforcing a noisy shared-CI speed ratio.
    import re
    import statistics
    for size in (16, 256, 4096):
        timings = {'static': [], 'native': []}
        for repeat in range(3):
            for mode in (('static', 'native') if repeat % 2 == 0 else ('native', 'static')):
                name = 'static.v' if mode == 'static' else 'v'
                declaration = ('' if mode == 'static' else
                               f'var v[{size}] := {{' + ','.join(['2'] * size) + '}; ')
                registration = f'vector static.v {size} 2\n' if mode == 'static' else ''
                code = declaration + f'{name}[0] := global.x; global.y := sum({name});'
                body = ('var global.x 3\nvar global.y 0\n' + registration +
                        'plc logic.plc\nrun 100\nbenchmark 20000\nqualify 20000\n' +
                        f'expect global.y {2 * size + 1}')
                result = run(case(body), code, timeout=30)
                assert result.returncode == 0, result.stdout + result.stderr
                match = re.search(r'BENCHMARK ns/scan ([0-9.eE+-]+)', result.stdout)
                assert match, result.stdout
                timing = float(match.group(1))
                assert 0 < timing < float('inf'), timing
                qualification = re.search(r'QUALIFY allocations (\d+) max_ns ([0-9.eE+-]+)', result.stdout)
                assert qualification, result.stdout
                allocations = int(qualification.group(1))
                maximum = float(qualification.group(2))
                assert 0 < maximum < float('inf'), maximum
                if mode == 'static':
                    assert allocations == 0, (size, allocations)
                print(f'PLC vector N={size} {mode}: allocations={allocations}/20000 scans, '
                      f'observed max={maximum:.1f} ns', flush=True)
                timings[mode].append(timing)
                print(f'PLC vector N={size} {mode} repeat={repeat}: {timing:.1f} ns/scan', flush=True)
        static = statistics.median(timings['static'])
        native = statistics.median(timings['native'])
        print(f'PLC vector benchmark N={size}: static={static:.1f} ns/scan, '
              f'native={native:.1f} ns/scan, native/static={native/static:.2f}x')

    for suite in ('', 'case missing_end\n', 'run 1\n',
                  'case same\nend\ncase same\nend\n'):
        result = run(suite)
        assert result.returncode == 2, result

    result = run(case(setup + 'expect global.x 1'),
                 'while (global.x >= 0) { global.x := global.x + 1; };', timeout=1)
    assert result.returncode == 124, result.stdout + result.stderr
    assert 'timeout' in result.stderr, result.stderr

print('Standalone PLC runner: real expressions, library calls, isolation, '
      'diagnostics, invalid inputs and timeout passed.')
