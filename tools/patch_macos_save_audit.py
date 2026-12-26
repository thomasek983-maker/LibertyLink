#!/usr/bin/env python3
"""Optional diagnostic-only patch for the exact pinned x86recomp source checkout."""
from pathlib import Path
import hashlib, subprocess, sys
EXPECTED_COMMIT="81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3"
EXPECTED_SHA256="eeac639bd0a814f0cc3be65715bece29cf0278548b10413a6fa8b1619097ac8d"
def once(s,a,b):
    if s.count(a)!=1: raise ValueError(f"Unverified runtime audit anchor: {a}")
    return s.replace(a,b,1)
def transform(s):
    s=once(s,'#include "runtime/log.h"','#include "runtime/log.h"\n#include "llmp_save_path_audit.h"')
    s=once(s,'  f->fd = fd;','''  f->fd = fd;
  if (llmp_save_audit::enabled())
    llmp_save_audit::report(fd,gpath,DataDir(),write?llmp_save_audit::Operation::WriteOpen:llmp_save_audit::Operation::ReadOpen);''')
    a='  lseek(fd, at + r, SEEK_SET);'
    s=once(s,a,a+'''
  if(write&&r>0&&llmp_save_audit::enabled())llmp_save_audit::report(fd,{},DataDir(),llmp_save_audit::Operation::Write);''')
    a='  ssize_t r = n ? write(fd, GPtr(buf), n) : 0;'
    s=once(s,a,a+'''
  if(r>0&&llmp_save_audit::enabled())llmp_save_audit::report(fd,{},DataDir(),llmp_save_audit::Operation::Write);''')
    a='''  if (pos < 0 || ftruncate(fd, pos) != 0) {
    SetLastError(fd < 0 ? kErrorInvalidHandle : ErrnoToWin(errno));
    return 0;
  }
  return 1;'''
    s=once(s,a,a.replace('  return 1;','  if(llmp_save_audit::enabled())llmp_save_audit::report(fd,{},DataDir(),llmp_save_audit::Operation::Truncate);\n  return 1;'))
    a='''  if (n < 0) ok = false;
  close(in);
  close(out);'''
    s=once(s,a,'''  if (n < 0) ok = false;
  if(ok&&llmp_save_audit::enabled())llmp_save_audit::report(out,to,DataDir(),llmp_save_audit::Operation::CopyWrite);
  close(in);
  close(out);''')
    return s
def patch(repo):
    if subprocess.check_output(["git","-C",str(repo),"rev-parse","HEAD"],text=True).strip()!=EXPECTED_COMMIT:raise ValueError("Not the reviewed x86recomp commit")
    if subprocess.check_output(["git","-C",str(repo),"status","--porcelain","--untracked-files=all"],text=True).strip():raise ValueError("Use a clean dedicated runtime checkout")
    path=repo/"src/runtime/hle/kernel32_file.cpp"
    if hashlib.sha256(path.read_bytes()).hexdigest()!=EXPECTED_SHA256:raise ValueError("Runtime file fingerprint mismatch")
    header=path.with_name("llmp_save_path_audit.h")
    if header.exists():raise ValueError("Audit already installed")
    patched=transform(path.read_text())
    header.write_bytes((Path(__file__).resolve().parent.parent/"game-adapters/liberty-pro-max/llmp_save_path_audit.h").read_bytes())
    path.write_text(patched)
    print("Applied optional diagnostic-only save FD observation; not a sandbox or live gameplay proof")
if __name__=="__main__":
    try:
        if len(sys.argv)!=2:raise ValueError("Usage: patch_macos_save_audit.py <clean pinned x86recomp checkout>")
        patch(Path(sys.argv[1]).resolve())
    except (ValueError,OSError,subprocess.CalledProcessError) as e:
        sys.exit(str(e))
