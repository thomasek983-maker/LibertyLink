/** Browser-facing public directory contract. Nothing here can launch GTA,
 * carry an account token, or set a LAN endpoint. */
export const plannedActivities = ["Jobs", "Apartments", "Garages", "Racing", "Minigames"] as const;

export type ActivityName = typeof plannedActivities[number];
export type CommunityServer = {
  id: "official-community"; name: string; description: string; mode: "Freeroam";
  persistent: true; campaign: false; equalPlayerAccess: true;
  playerOperators: false; privilegedTrainer: false; plannedActivities: ActivityName[];
  maxPlayers: number; online: boolean; players: number | null; joinable: boolean; reason: string;
};
export type Directory = { registrationOpen: boolean; servers: CommunityServer[] };
export type DirectoryState =
  | { kind: "loading" }
  | { kind: "error"; message: string }
  | { kind: "ready"; directory: Directory; checkedAt: number };

const invalid = "The endpoint did not return a compatible Community directory.";
const object = (v: unknown): v is Record<string, unknown> => v !== null && typeof v === "object" && !Array.isArray(v);
const text = (v: unknown, max: number, empty = false): v is string =>
  typeof v === "string" && Array.from(v).length <= max && (empty || !!v.trim()) && !/[\u0000-\u001f\u007f-\u009f]/.test(v);
const integer = (v: unknown, min: number, max: number): v is number =>
  typeof v === "number" && Number.isInteger(v) && v >= min && v <= max;

export function parseDirectory(value: unknown): Directory {
  if (!object(value) || typeof value.registrationOpen !== "boolean" || !Array.isArray(value.servers) || value.servers.length !== 1) throw new Error(invalid);
  const s: unknown = value.servers[0];
  if (!object(s) || s.id !== "official-community" || s.mode !== "Freeroam" ||
      s.persistent !== true || s.campaign !== false || s.equalPlayerAccess !== true ||
      s.playerOperators !== false || s.privilegedTrainer !== false ||
      !text(s.name, 64) || !text(s.description, 280, true) || !text(s.reason, 280, true) ||
      !integer(s.maxPlayers, 1, 4) || typeof s.online !== "boolean" || typeof s.joinable !== "boolean" ||
      !(s.players === null || integer(s.players, 0, s.maxPlayers)) ||
      (!s.online && (s.players !== null || s.joinable)) || (s.joinable && s.players === null) ||
      !Array.isArray(s.plannedActivities) || s.plannedActivities.length !== plannedActivities.length ||
      !plannedActivities.every(activity => (s.plannedActivities as unknown[]).includes(activity))) throw new Error(invalid);
  // Build an allowlisted object so no URL, credential or undocumented field from the remote
  // response can accidentally become an action or appear in persistent settings.
  return { registrationOpen: value.registrationOpen, servers: [{
    id: s.id, name: s.name, description: s.description, mode: s.mode,
    persistent: s.persistent, campaign: s.campaign, equalPlayerAccess: s.equalPlayerAccess,
    playerOperators: s.playerOperators, privilegedTrainer: s.privilegedTrainer,
    plannedActivities: [...plannedActivities], maxPlayers: s.maxPlayers,
    online: s.online, players: s.players, joinable: s.joinable, reason: s.reason,
  }] };
}

export function safeDirectoryError(error: unknown): string {
  const known = [
    "Community HTTPS endpoint is not configured.",
    "Community HTTPS configuration is invalid.",
    "Community HTTPS endpoint is unreachable or untrusted.",
    "Community endpoint did not return a successful directory response.",
    "Community response exceeded the size limit.",
    "Community endpoint did not return JSON.",
    "Community response could not be read.",
    "Community endpoint did not return a compatible directory.",
    invalid,
    "Could not initialize the secure Community client.",
    "Community directory task failed.",
  ];
  const message = typeof error === "string" ? error : error instanceof Error ? error.message : "";
  return known.includes(message) ? message : "The Community directory bridge is unavailable in this launcher.";
}

export async function fetchCommunityDirectory(call: () => Promise<unknown>, now = Date.now): Promise<DirectoryState> {
  try {
    const directory = parseDirectory(await call());
    return { kind: "ready", directory, checkedAt: now() };
  } catch (error) {
    return { kind: "error", message: safeDirectoryError(error) };
  }
}

/** Capabilities of this development client, never taken from remote metadata. */
export const communityLaunchAvailable = false;
