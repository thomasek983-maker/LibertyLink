"""Run the disposable Linux encrypted Community backup/restore drill."""
from pathlib import Path
import subprocess
import sys

if sys.platform != 'linux':
    raise SystemExit('Encrypted Community restore drill requires Linux')

root = Path(__file__).resolve().parent
subprocess.run(['node', root/'verify-community-backup.mjs'], check=True, timeout=120)
