"""Exact Go transport with synthetic issuer; two generation peers and two legacy peers."""
import sys,tempfile
from macos_community_lct1_go_fixture import run
with tempfile.TemporaryDirectory() as d:
    run(sys.argv[1],sys.argv[2],d,expected_consumed=5)
