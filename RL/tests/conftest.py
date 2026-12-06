"""Locate the built rloop_native module. Set RLOOP_NATIVE_DIR to the directory that holds it
(by default CMake writes it to <build dir>/python). Also puts RL/ on sys.path so tests can
import the rloop_rl package."""
import os
import sys

native_dir = os.environ.get("RLOOP_NATIVE_DIR")
if native_dir:
    sys.path.insert(0, native_dir)
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
