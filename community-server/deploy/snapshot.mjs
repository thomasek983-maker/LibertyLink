// SPDX-License-Identifier: GPL-3.0-only
// Run as the database owner. The parent directory must already be private.
import { DatabaseSync, backup } from 'node:sqlite';
import { chmodSync, linkSync, lstatSync, mkdtempSync, rmSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

export async function snapshot(source, target) {
  // This operator utility relies on POSIX ownership and permission semantics.
  if(typeof process.getuid!=='function') throw new Error('Snapshot requires POSIX ownership and permissions');
  const parent=dirname(resolve(target));
  const dir=lstatSync(parent);
  if(!dir.isDirectory() || (dir.mode & 0o077) || dir.uid!==process.getuid()) {
    throw new Error('Use a private output directory owned by the operator');
  }
  if(!lstatSync(source).isFile()) throw new Error('Expected SQLite file');
  const stage=mkdtempSync(join(parent,'.snapshot-'));
  try {
    const file=join(stage,'snapshot.sqlite');
    const db=new DatabaseSync(source,{readOnly:true});
    try { await backup(db,file); } finally { db.close(); }
    chmodSync(file,0o600);
    const copy=new DatabaseSync(file);
    try {
      copy.exec('PRAGMA trusted_schema=OFF; PRAGMA journal_mode=DELETE; PRAGMA secure_delete=ON; DELETE FROM sessions');
      // Recovery codes are single-use security credentials, not durable
      // profile data. A previously consumed code must never reappear when
      // an older sanitized snapshot is restored. Legacy schemas have no table.
      const hasRecovery=copy.prepare("SELECT 1 FROM sqlite_schema WHERE type='table' AND name='account_recovery_codes'").get();
      if(hasRecovery) copy.exec('DELETE FROM account_recovery_codes');
      const settings=JSON.parse(copy.prepare('SELECT data FROM settings WHERE id=1').get().data);
      copy.prepare('UPDATE settings SET data=? WHERE id=1').run(JSON.stringify({...settings,allowRegistration:false}));
      copy.exec('VACUUM');
      if(copy.prepare('PRAGMA integrity_check').get().integrity_check!=='ok' ||
         copy.prepare('PRAGMA foreign_key_check').get() ||
         copy.prepare('SELECT 1 FROM sessions').get() ||
         (hasRecovery && copy.prepare('SELECT 1 FROM account_recovery_codes').get())) throw new Error('Invalid snapshot');
    } finally { copy.close(); }
    // link fails on an existing target, including symlinks. Never replace a live file.
    linkSync(file,target);
  } finally { rmSync(stage,{recursive:true,force:true}); }
}
if(process.argv[1]&&pathToFileURL(resolve(process.argv[1])).href===import.meta.url){
  if(process.argv.length!==4) throw new Error('Usage: node snapshot.mjs source.sqlite NEW.sqlite');
  process.umask(0o077);
  await snapshot(process.argv[2],process.argv[3]);
}
