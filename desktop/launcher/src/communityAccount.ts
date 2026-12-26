/** Exact native public account view. The token deliberately has no WebView
 * representation. No URL, remote error body or LAN/game action is accepted. */
export const preferences = ["Freeroam", "Jobs", "Racing", "Minigames"] as const;
export type PreferredMode = typeof preferences[number];
export type AccountView =
  | { kind: "signedOut" }
  | { kind: "signedIn"; account: { id: string; username: string }; preferredMode: PreferredMode };

const object = (value: unknown): value is Record<string, unknown> =>
  value !== null && typeof value === "object" && !Array.isArray(value);
const exactKeys = (value: Record<string, unknown>, keys: string[]) =>
  Object.keys(value).length === keys.length && keys.every(k => Object.hasOwn(value, k));

export function parseAccountView(value: unknown): AccountView {
  if (!object(value)) throw new Error("invalid_response");
  if (value.kind === "signedOut" && exactKeys(value, ["kind"])) return { kind: "signedOut" };
  if (value.kind !== "signedIn" || !exactKeys(value, ["kind", "account", "preferredMode"]) ||
      !object(value.account) || !exactKeys(value.account, ["id", "username"]) ||
      typeof value.account.id !== "string" || !/^[a-f0-9]{32}$/.test(value.account.id) ||
      typeof value.account.username !== "string" || !validUsername(value.account.username) ||
      !preferences.includes(value.preferredMode as PreferredMode)) throw new Error("invalid_response");
  return { kind: "signedIn", account: { id: value.account.id, username: value.account.username },
    preferredMode: value.preferredMode as PreferredMode };
}

export function validUsername(value: string): boolean { return /^[A-Za-z0-9_-]{3,24}$/.test(value); }
export function validPassword(value: string): boolean {
  const chars = Array.from(value);
  return chars.length >= 12 && chars.every(c => c.length !== 1 || c.charCodeAt(0) < 0xd800 || c.charCodeAt(0) > 0xdfff)
    && new TextEncoder().encode(value).byteLength <= 128;
}
const errorCodes = [
  "not_configured", "invalid_configuration", "directory_unavailable", "invalid_response",
  "invalid_input", "already_signed_in", "invalid_credentials", "registration_closed",
  "username_unavailable", "rate_limited", "session_expired", "not_signed_in",
  "wrong_password", "operation_failed", "logout_unconfirmed", "password_unconfirmed",
  "account_task_failed"
] as const;
export type AccountErrorCode = typeof errorCodes[number];
export function safeAccountError(error: unknown): AccountErrorCode {
  const code = typeof error === "string" ? error : error instanceof Error ? error.message : "";
  return errorCodes.includes(code as AccountErrorCode) ? code as AccountErrorCode : "account_task_failed";
}
