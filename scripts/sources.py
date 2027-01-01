#!/usr/bin/env python3
"""sources.py NEO98: the sources to compile for NetBSD/i386: Neo98's own list, which follows its versions, and sources-port.txt."""
import os, sys
ours = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sources-port.txt')).read().split()
os.chdir(sys.argv[1]); sys.path.insert(0, 'tools')
import native_app
print('\n'.join(dict.fromkeys([f'src/{s}.cpp' for s in native_app.runtime_sources()] + ours)))
