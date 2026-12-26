import test from "node:test";
import assert from "node:assert/strict";
import { parseAccountView, safeAccountError, validUsername, validPassword } from "../src/communityAccount.ts";

test("public account identity is exact and never accepts bearer or undocumented authority fields", ()=>{
  const account={id:"a".repeat(32),username:"Fixture_user"};
  const good={kind:"signedIn",account,preferredMode:"Jobs"};
  assert.deepEqual(parseAccountView(good),good);
  assert.deepEqual(parseAccountView({kind:"signedOut"}),{kind:"signedOut"});
  for(const invalid of [
    {...good,token:"secret"},{...good,account:{...account,admin:true}},
    {...good,preferredMode:"Story"},{...good,account:{...account,id:"bad"}},
    {...good,account:{...account,username:"bad name"}},
    {kind:"signedOut",token:"secret"},{kind:"signedIn",account}
  ]) assert.throws(()=>parseAccountView(invalid));
  assert.equal(safeAccountError("session_expired"),"session_expired");
  assert.equal(safeAccountError(Error("token=secret")),"account_task_failed");
});

test("account form checks the exact server username and UTF-8 password boundary", ()=>{
  assert.ok(validUsername("Player_1-"));assert.ok(!validUsername("ab"));assert.ok(!validUsername("user@site"));
  assert.ok(validPassword("a".repeat(12)));assert.ok(validPassword("š".repeat(12)));
  assert.ok(!validPassword("a".repeat(11)));assert.ok(!validPassword("a".repeat(129)));
  assert.ok(!validPassword("a".repeat(12)+"\uD800"));
});
