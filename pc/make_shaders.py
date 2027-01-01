#!/usr/bin/env python3
"""Compiles shaders/ with glslangValidator into arrays of SPIR-V, for gx_vk.cpp."""
import os, re, subprocess, sys, tempfile
here = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'shaders')
def text(name):
    return re.sub(r'#include "(.+?)"\n', lambda m: text(m[1]), open(os.path.join(here, name), encoding='utf-8').read())
print('// Made by make_shaders.py\n#include <stdint.h>')
for name, what, defines in [('scene.vert', 'scene_vert', ''), ('scene.frag', 'scene_frag', ''), ('first.frag', 'first_frag', ''), ('trace.comp', 'trace_comp', ''), ('gather.comp', 'gather_comp', ''), ('smooth.comp', 'smooth_comp', ''), ('sun.vert', 'sun_vert', ''), ('sun.frag', 'sun_frag', '')]:
    body = re.sub(r'(#version \d+\n)', lambda m: m[1] + defines, text(name), count=1)
    with tempfile.TemporaryDirectory() as folder:
        source, out = os.path.join(folder, 's' + os.path.splitext(name)[1]), os.path.join(folder, 'o.spv')
        open(source, 'w').write(body)
        done = subprocess.run(['glslangValidator', '--target-env', 'vulkan1.3', source, '-o', out], capture_output=True, text=True)
        if done.returncode:
            sys.exit(name + '\n' + done.stdout)
        code = open(out, 'rb').read()
    words = [str(int.from_bytes(code[i:i + 4], 'little')) for i in range(0, len(code), 4)]
    print('static const uint32_t %s[] = {%s};' % (what, ','.join(words)))
