#!/usr/bin/env python3
"""Verify the append-only candidate table against a pinned public static mission audit."""
from pathlib import Path
import hashlib, re, sys
ROOT=Path(__file__).resolve().parent.parent
AUDIT_SHA256="0c18a049a3425dd28d0b83177af2af60dbeaa1346b2584d9760cfffc5da1349f"
LEGACY33=("roman1","roman2","roman3","roman4","roman5","roman6","roman7",
 "roman8m","roman9","roman10m","roman11","roman12","roman13","roman14",
 "vlad1","vlad2","vlad3","vlad4","jacob1","jacob2","jacob3m",
 "faustin1","faustin2","faustin3","faustin4","faustin5","faustin6","faustin7",
 "brucie1","brucie2","brucie4","brucie5m","michelle1")
ADDED=("manny1","manny2","manny3","elizabeta1","elizabeta2","elizabeta3","elizabeta4",
 "playboy2","playboy3","playboy4","dwayne1","dwayne3","packie1","packie2","packie3",
 "francis1","francis3","francis4","francis5","francis6","derrick1","derrick2","derrick3",
 "gerry1","gerry2","gerry4","gerry5","ray1","ray2","ray3","ray4","ray5","ray6",
 "bernie1","bernie2","bernie3","gambetti1","gambetti2","gambetti3","jimmy1","jimmy2","jimmy3",
 "bell2","bell3m","bell5","bell6","bell7","cia1","cia2","cia3","cia4","finale2")
def check(audit_path):
    header=(ROOT/"game-adapters/liberty-pro-max/llmp_native_net.h").read_text()
    m=re.search(r"array<std::string_view,(\d+)> mission_script_names\{([^}]+)\};",header)
    if not m:raise ValueError("Missing native candidate table")
    names=tuple(re.findall(r'"([^"]+)"',m.group(2)))
    maximum=re.search(r"const maxMissionCandidate=(\d+)",(ROOT/"dedicated-server/main.go").read_text())
    if not maximum or int(maximum.group(1))!=len(names) or int(m.group(1))!=len(names) or len(names)>255:
        raise ValueError("Candidate wire count mismatch")
    if len(set(names))!=len(names) or names!=LEGACY33+ADDED:
        raise ValueError("Candidate IDs changed or duplicates")
    b=audit_path.read_bytes()
    if hashlib.sha256(b).hexdigest()!=AUDIT_SHA256:raise ValueError("Static mission audit is not the reviewed pinned file")
    sections={name:body for name,body in re.findall(r"(?m)^## IV ([a-z0-9_]+)\n(.*?)(?=^## |\Z)",b.decode(),re.S|re.M)}
    for index,name in enumerate(names):
        summary=re.search(r"entities created: (\d+); pass: REGISTER_MISSION_PASSED; death/arrest handler: yes",sections.get(name,""))
        if not summary or (index>=33 and int(summary.group(1))==0):
            raise ValueError(f"No reviewed full-mission evidence for {name}")
    print(f"Verified {len(names)} stable exact candidate IDs against pinned public audit; classification only")
if __name__=="__main__":
    try:
        if len(sys.argv)!=2:raise ValueError("Usage: check_story_catalog.py <pinned docs/missions.md>")
        check(Path(sys.argv[1]))
    except (ValueError,OSError) as e:
        sys.exit(str(e))
