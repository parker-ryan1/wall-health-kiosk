"""Starts the demo from any folder: python demo.py"""
import runpy
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.argv[1:1] = ["--demo"]
runpy.run_module("kiosk", run_name="__main__")
