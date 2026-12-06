#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Compile the actual eight command entry points with mocked AmigaOS calls."""
import os
import subprocess
import tempfile
from pathlib import Path

with tempfile.TemporaryDirectory() as work:
    for kind in range(8):
        exe = Path(work) / f'cli{kind}'
        subprocess.run([os.environ.get('CC','cc'), '-std=c11','-O2','-Wall','-Wextra','-Werror',
                        '-Iinclude','-Iscripts/paula','-include','scripts/paula/test_cli_mock.h',
                        f'-DPAULA_CLI_KIND={kind}','scripts/paula/amiga/paula_cli.c','-o',str(exe)],check=True)
        def run(args=(),flag=None,rc=0):
            env={**os.environ}
            for k in ('UNSUPPORTED','DISABLED','BAD_ABI'):
                env.pop(k,None)
            if flag: env[flag]='1'
            p=subprocess.run([str(exe),*args],capture_output=True,text=True,env=env)
            assert p.returncode==rc,(kind,args,flag,p.returncode,p.stderr)
            if rc: assert not p.stdout and p.stderr
            elif kind!=7: assert not p.stdout and not p.stderr
            return p.stdout
        args=['50'] if kind in (5,6) else []
        out=run(args)
        if kind==7:
            words=[int(x,16) for x in out.split()]
            assert len(words)==128 and words[:4]==[0x5041554c,1,128,7]
            assert words[96:98]==[0x504d4958,5]
            assert len(run(flag='DISABLED').split())==128
        else:
            run(args,flag='DISABLED',rc=20)
        for flag in ('UNSUPPORTED','BAD_ABI'):
            run(args,flag=flag,rc=20)
        if kind in (5,6):
            for v in ('0','1','100','000100'):
                run([v])
            for bad in ('','-1','101','100000000000000000000000','+50','50x','12.5',' 50 '):
                run([bad],rc=20)
            run([],rc=20)
            run(['1','2'],rc=20)
        else:
            run(['extra'],rc=20)
print('All eight actual CLI entry points passed with mocked host discovery, argument validation, renderer flags and snapshot output')
