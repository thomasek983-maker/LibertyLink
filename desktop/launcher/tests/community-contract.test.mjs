import test from "node:test";
import assert from "node:assert/strict";
import { parseDirectory, fetchCommunityDirectory, safeDirectoryError, plannedActivities, communityLaunchAvailable } from "../src/community.ts";

const fixture = () => ({
  registrationOpen: false,
  servers: [{
    id: "official-community", name: "LibertyLink Community", description: "Official community server",
    mode: "Freeroam", persistent: true, campaign: false, equalPlayerAccess: true,
    playerOperators: false, privilegedTrainer: false, plannedActivities: [...plannedActivities],
    maxPlayers: 4, online: false, players: null, joinable: false,
    reason: "Public gameplay transport is not yet verified",
  }],
});

test("offline directory retains unknown player count, no credential/URL/action field", () => {
  const x = fixture(); x.servers[0].url = "https://invalid.test/admin"; x.token = "must-not-copy";
  const parsed = parseDirectory(x);
  assert.equal(parsed.servers[0].players, null);
  assert.equal(parsed.servers[0].joinable, false);
  assert.equal(parsed.registrationOpen, false);
  assert.ok(!("token" in parsed) && !("url" in parsed.servers[0]));
});

test("rejects foreign LAN/story/operator/trainer policy and contradictory metadata", () => {
  for (const [field, value] of Object.entries({
    id: "lan", mode: "Story", campaign: true, playerOperators: true, privilegedTrainer: true,
    equalPlayerAccess: false, persistent: false, players: 2, joinable: true, maxPlayers: 999,
    plannedActivities: ["Trainer"],
  })) {
    const x = fixture(); x.servers[0][field] = value;
    assert.throws(() => parseDirectory(x), Error, field);
  }
  const missing = fixture(); delete missing.servers[0].players;
  assert.throws(() => parseDirectory(missing));
});

test("API-reported online and joinable still cannot launch gameplay", async () => {
  const x = fixture(); Object.assign(x.servers[0], { online: true, players: 2, joinable: true });
  const result = await fetchCommunityDirectory(async () => x, () => 123);
  assert.equal(result.kind, "ready");
  assert.equal(result.checkedAt, 123);
  assert.equal(result.directory.servers[0].players, 2);
  assert.equal(communityLaunchAvailable, false);
});

test("refresh failures contain no stale data or potentially sensitive native errors", async () => {
  const result = await fetchCommunityDirectory(async () => { throw Error("https://my-test-host.invalid/private?token=123"); });
  assert.equal(result.kind, "error");
  assert.equal("directory" in result, false);
  assert.ok(!result.message.includes("token=123"));
  assert.equal(safeDirectoryError("Community HTTPS endpoint is not configured."), "Community HTTPS endpoint is not configured.");
});
