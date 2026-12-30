"""Exercise app session recovery with inert core, settings and worker boundaries."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

here = Path(__file__).resolve().parent
source = (here.parents[1] / 'src/gharqad/ui/setting/AppProxyPanel.cpp').read_text(encoding='utf-8')
methods = []
for name in ('startConfigured', 'coreLost', 'requestStop', 'smartTick',
             'scheduleRecovery', 'startupFinished'):
    signature = f'void AppProxyPanel::{name}('
    assert source.count(signature) == 1, signature
    start = source.index(signature)
    methods.append(source[start:source.index('\n}', start) + 2])
fixture = (here / 'recovery.cpp.in').read_text(encoding='utf-8')
assert fixture.count('// @controller@') == 1
with tempfile.TemporaryDirectory() as work:
    unit = Path(work) / 'recovery.cpp'
    unit.write_text(fixture.replace('// @controller@', '\n'.join(methods)), encoding='utf-8')
    binary = Path(work) / ('recovery.exe' if os.name == 'nt' else 'recovery')
    flags = subprocess.check_output(['pkg-config', '--cflags', '--libs', 'Qt6Core'], text=True)
    subprocess.run([*shlex.split(os.environ.get('CXX', 'g++')), '-std=c++20', '-fPIC',
                    '-I', str(here.parents[1] / 'src'), str(unit), '-o', str(binary), *shlex.split(flags)], check=True)
    subprocess.run([str(binary)], check=True, timeout=15)
