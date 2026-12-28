// SPDX-License-Identifier: GPL-3.0-only
//! Account operations are native-only and intentionally unable to launch GTA,
//! select a different origin, issue gameplay tickets, or access LAN settings.
use super::{Directory, Endpoint, MAX_JSON};
use reqwest::{header, Method, StatusCode};
use serde::{de::DeserializeOwned, Deserialize, Serialize};
use std::{io::Read, time::{Duration, Instant}};
use zeroize::Zeroizing;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum AccountError {
    NotConfigured, InvalidConfiguration, DirectoryUnavailable, InvalidResponse,
    InvalidInput, AlreadySignedIn, InvalidCredentials, RegistrationClosed,
    UsernameUnavailable, RateLimited, SessionExpired, NotSignedIn,
    WrongPassword, OperationFailed, LogoutUnconfirmed, PasswordUnconfirmed,
}

impl AccountError {
    /// Fixed local codes only. Never disclose URL, body, token, password,
    /// transport diagnostics, or arbitrary server-supplied error messages.
    pub fn code(self) -> &'static str {
        match self {
            Self::NotConfigured => "not_configured",
            Self::InvalidConfiguration => "invalid_configuration",
            Self::DirectoryUnavailable => "directory_unavailable",
            Self::InvalidResponse => "invalid_response",
            Self::InvalidInput => "invalid_input",
            Self::AlreadySignedIn => "already_signed_in",
            Self::InvalidCredentials => "invalid_credentials",
            Self::RegistrationClosed => "registration_closed",
            Self::UsernameUnavailable => "username_unavailable",
            Self::RateLimited => "rate_limited",
            Self::SessionExpired => "session_expired",
            Self::NotSignedIn => "not_signed_in",
            Self::WrongPassword => "wrong_password",
            Self::OperationFailed => "operation_failed",
            Self::LogoutUnconfirmed => "logout_unconfirmed",
            Self::PasswordUnconfirmed => "password_unconfirmed",
        }
    }
    fn directory(error: &'static str) -> Self {
        match error {
            "Community HTTPS endpoint is not configured." => Self::NotConfigured,
            "Community HTTPS configuration is invalid." => Self::InvalidConfiguration,
            _ => Self::DirectoryUnavailable,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Deserialize, Serialize)]
pub enum PreferredMode { Freeroam, Jobs, Racing, Minigames }

#[derive(Clone, Debug, PartialEq, Eq, Deserialize, Serialize)]
#[serde(deny_unknown_fields)]
pub struct Identity { pub id: String, pub username: String }

/// The only account object returned to the WebView. No token field exists.
#[derive(Clone, Debug, PartialEq, Eq, Serialize)]
#[serde(tag = "kind", rename_all = "camelCase")]
pub enum AccountView {
    SignedOut,
    SignedIn { account: Identity, #[serde(rename = "preferredMode")] preferred_mode: PreferredMode },
}

struct Session {
    token: Zeroizing<String>,
    account: Identity,
    expires_at: Instant,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct AuthReply {
    account: Identity,
    preferred_mode: PreferredMode,
    token: String,
    expires_in: u64,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct MeReply { id: String, username: String, preferred_mode: PreferredMode }
impl MeReply {
    fn identity(&self) -> Identity { Identity { id: self.id.clone(), username: self.username.clone() } }
    fn view(self) -> AccountView {
        AccountView::SignedIn { account: Identity { id: self.id, username: self.username }, preferred_mode: self.preferred_mode }
    }
}

#[derive(Deserialize, Serialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct Preference { preferred_mode: PreferredMode }
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct LogoutReply { ok: bool }
#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct SignedOutReply { signed_out: bool }
#[derive(Serialize)]
struct Credentials<'a> { username: &'a str, password: &'a str }
#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct Password<'a> { current_password: &'a str, new_password: &'a str }

#[derive(Clone, Copy, PartialEq, Eq)]
enum Route { Login, Register, Me, Preference, Logout, LogoutAll, Password }
impl Route {
    fn spec(self) -> (Method, &'static str, StatusCode) {
        match self {
            Self::Login => (Method::POST, "/v1/login", StatusCode::OK),
            Self::Register => (Method::POST, "/v1/accounts", StatusCode::CREATED),
            Self::Me => (Method::GET, "/v1/me", StatusCode::OK),
            Self::Preference => (Method::PATCH, "/v1/me", StatusCode::OK),
            Self::Logout => (Method::POST, "/v1/logout", StatusCode::OK),
            Self::LogoutAll => (Method::POST, "/v1/logout-all", StatusCode::OK),
            Self::Password => (Method::POST, "/v1/password", StatusCode::OK),
        }
    }
    fn session(self) -> bool { !matches!(self, Self::Login | Self::Register) }
    fn failure(self, status: StatusCode) -> AccountError {
        match status {
            StatusCode::UNAUTHORIZED if self == Self::Login => AccountError::InvalidCredentials,
            StatusCode::UNAUTHORIZED if self.session() => AccountError::SessionExpired,
            StatusCode::FORBIDDEN if self == Self::Register => AccountError::RegistrationClosed,
            StatusCode::FORBIDDEN if self == Self::Password => AccountError::WrongPassword,
            StatusCode::CONFLICT if self == Self::Register => AccountError::UsernameUnavailable,
            StatusCode::TOO_MANY_REQUESTS => AccountError::RateLimited,
            StatusCode::BAD_REQUEST => AccountError::InvalidInput,
            _ => AccountError::OperationFailed,
        }
    }
}

fn username_valid(value: &str) -> bool {
    (3..=24).contains(&value.len()) &&
        value.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
}
fn password_valid(value: &str) -> bool {
    value.len() <= 128 && value.chars().count() >= 12
}
fn token_valid(value: &str) -> bool {
    value.len() == 43 &&
        value.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
}
fn identity_valid(account: &Identity) -> bool {
    account.id.len() == 32 && account.id.bytes().all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b)) &&
        username_valid(&account.username)
}
fn body<T: Serialize>(value: &T) -> Result<Vec<u8>, AccountError> {
    serde_json::to_vec(value).map_err(|_| AccountError::InvalidInput)
}

impl Endpoint {
    // The caller cannot supply a URL/method/path. Each account command is
    // represented by a closed Route variant with fixed request/response types.
    fn account_json<T: DeserializeOwned>(&self, route: Route, token: Option<&str>, data: Option<Vec<u8>>) -> Result<T, AccountError> {
        if route.session() != token.is_some() || token.is_some_and(|t| !token_valid(t))
            || data.as_ref().is_some_and(|bytes| bytes.len() > 8192) {
            return Err(AccountError::InvalidInput);
        }
        let (method, path, expected) = route.spec();
        let url = self.origin.join(path).map_err(|_| AccountError::InvalidConfiguration)?;
        let mut request = self.client.request(method, url)
            .header(header::ACCEPT, "application/json")
            .header(header::CACHE_CONTROL, "no-store");
        if let Some(token) = token {
            request = request.bearer_auth(token);
        }
        if let Some(data) = data {
            request = request.header(header::CONTENT_TYPE, "application/json").body(data);
        }
        let mut response = request.send().map_err(|_| AccountError::OperationFailed)?;
        if response.status() != expected { return Err(route.failure(response.status())); }
        if response.content_length().is_some_and(|len| len > MAX_JSON as u64)
            || !response.headers().get(header::CONTENT_TYPE).and_then(|v| v.to_str().ok())
                .is_some_and(|v| v.split(';').next().is_some_and(|m| m.trim().eq_ignore_ascii_case("application/json")))
            || !response.headers().get(header::CACHE_CONTROL).and_then(|v| v.to_str().ok())
                .is_some_and(|v| v.split(',').any(|part| part.trim().eq_ignore_ascii_case("no-store")))
        { return Err(AccountError::InvalidResponse); }
        let mut bytes = Zeroizing::new(Vec::new());
        (&mut response).take((MAX_JSON + 1) as u64).read_to_end(&mut bytes)
            .map_err(|_| AccountError::InvalidResponse)?;
        if bytes.len() > MAX_JSON { return Err(AccountError::InvalidResponse); }
        serde_json::from_slice(&bytes).map_err(|_| AccountError::InvalidResponse)
    }
}

/// Construct once in native application state. Its Endpoint is immutable
/// across all operations; only the session changes. The native caller must
/// serialize access (Tauri does this with an application-owned Mutex).
pub struct AccountClient {
    endpoint: Result<Endpoint, &'static str>,
    session: Option<Session>,
}
impl AccountClient {
    pub fn write_official_preview_session(&mut self, writer: &mut impl std::io::Write) -> Result<(), AccountError> {
        self.required_session()?;
        let endpoint=self.endpoint.as_ref().map_err(|e|AccountError::directory(e))?;
        if endpoint.origin.as_str()!="https://144.24.204.196/" {return Err(AccountError::InvalidConfiguration);}
        self.me()?;
        let session=self.session.as_ref().ok_or(AccountError::NotSignedIn)?;
        writer.write_all(session.token.as_bytes()).map_err(|_|AccountError::OperationFailed)?;
        writer.flush().map_err(|_|AccountError::OperationFailed)
    }
    pub fn configured() -> Self { Self { endpoint: Endpoint::configured(), session: None } }
    pub fn directory(&self) -> Result<Directory, &'static str> {
        self.endpoint.as_ref().map_err(|e| *e)?.directory()
    }
    fn verified_endpoint(&self) -> Result<(&Endpoint, Directory), AccountError> {
        let endpoint = self.endpoint.as_ref().map_err(|e| AccountError::directory(e))?;
        let directory = endpoint.directory().map_err(AccountError::directory)?;
        Ok((endpoint, directory))
    }
    fn expire(&mut self) -> bool {
        if self.session.as_ref().is_some_and(|s| Instant::now() >= s.expires_at) {
            self.session = None;
            true
        } else { false }
    }
    fn required_session(&mut self) -> Result<(), AccountError> {
        if self.expire() { Err(AccountError::SessionExpired) }
        else if self.session.is_none() { Err(AccountError::NotSignedIn) }
        else { Ok(()) }
    }
    fn observe_failure(&mut self, error: AccountError) -> AccountError {
        if matches!(error, AccountError::SessionExpired | AccountError::InvalidResponse) {
            self.session = None;
        }
        error
    }

    fn authenticate(&mut self, route: Route, username: String, password: String) -> Result<AccountView, AccountError> {
        let password = Zeroizing::new(password);
        self.expire();
        if self.session.is_some() { return Err(AccountError::AlreadySignedIn); }
        if !username_valid(&username) || !password_valid(&password) { return Err(AccountError::InvalidInput); }
        let (endpoint, directory) = self.verified_endpoint()?;
        if route == Route::Register && !directory.registration_open { return Err(AccountError::RegistrationClosed); }
        let reply: AuthReply = endpoint.account_json(route, None,
            Some(body(&Credentials { username: &username, password: password.as_str() })?))?;
        let token = Zeroizing::new(reply.token);
        if !identity_valid(&reply.account) || !reply.account.username.eq_ignore_ascii_case(&username)
            || !token_valid(&token) || !(1..=604_800).contains(&reply.expires_in) {
            return Err(AccountError::InvalidResponse);
        }
        let expires_at = Instant::now() + Duration::from_secs(reply.expires_in);
        // Do not accept a token from an unverified account payload. Confirm
        // exact identity and preference through the real authenticated /me.
        let me: MeReply = endpoint.account_json(Route::Me, Some(&token), None)?;
        if !identity_valid(&me.identity()) || me.identity() != reply.account || me.preferred_mode != reply.preferred_mode
            || Instant::now() >= expires_at {
            return Err(AccountError::InvalidResponse);
        }
        self.session = Some(Session { token, account: reply.account, expires_at });
        Ok(me.view())
    }
    pub fn login(&mut self, username: String, password: String) -> Result<AccountView, AccountError> {
        self.authenticate(Route::Login, username, password)
    }
    pub fn register(&mut self, username: String, password: String) -> Result<AccountView, AccountError> {
        self.authenticate(Route::Register, username, password)
    }
    pub fn me(&mut self) -> Result<AccountView, AccountError> {
        if self.expire() { return Err(AccountError::SessionExpired); }
        if self.session.is_none() { return Ok(AccountView::SignedOut); }
        let result = (|| {
            let session = self.session.as_ref().ok_or(AccountError::NotSignedIn)?;
            let (endpoint, _) = self.verified_endpoint()?;
            if Instant::now() >= session.expires_at { return Err(AccountError::SessionExpired); }
            let reply: MeReply = endpoint.account_json(Route::Me, Some(&session.token), None)?;
            if reply.identity() != session.account || !identity_valid(&reply.identity()) {
                return Err(AccountError::InvalidResponse);
            }
            if Instant::now() >= session.expires_at { return Err(AccountError::SessionExpired); }
            Ok(reply.view())
        })();
        result.map_err(|e| self.observe_failure(e))
    }
    pub fn set_preference(&mut self, preferred_mode: PreferredMode) -> Result<AccountView, AccountError> {
        self.required_session()?;
        let result = (|| {
            let session = self.session.as_ref().ok_or(AccountError::NotSignedIn)?;
            let (endpoint, _) = self.verified_endpoint()?;
            if Instant::now() >= session.expires_at { return Err(AccountError::SessionExpired); }
            let reply: Preference = endpoint.account_json(Route::Preference, Some(&session.token),
                Some(body(&Preference { preferred_mode })?))?;
            if reply.preferred_mode != preferred_mode { return Err(AccountError::InvalidResponse); }
            let me: MeReply = endpoint.account_json(Route::Me, Some(&session.token), None)?;
            if me.identity() != session.account || !identity_valid(&me.identity()) || me.preferred_mode != preferred_mode {
                return Err(AccountError::InvalidResponse);
            }
            if Instant::now() >= session.expires_at { return Err(AccountError::SessionExpired); }
            Ok(me.view())
        })();
        result.map_err(|e| self.observe_failure(e))
    }
    pub fn logout(&mut self) -> Result<AccountView, AccountError> {
        // Explicit local sign-out always drops the token, even if the server
        // cannot acknowledge revocation. Never claim a remote logout then.
        let Some(session) = self.session.take() else { return Ok(AccountView::SignedOut); };
        let result = (|| {
            let (endpoint, _) = self.verified_endpoint()?;
            let reply: LogoutReply = endpoint.account_json(Route::Logout, Some(&session.token), Some(b"{}".to_vec()))?;
            if !reply.ok { return Err(AccountError::InvalidResponse); }
            Ok(())
        })();
        match result {
            Ok(()) | Err(AccountError::SessionExpired) => Ok(AccountView::SignedOut),
            Err(_) => Err(AccountError::LogoutUnconfirmed),
        }
    }
    pub fn logout_all(&mut self) -> Result<AccountView, AccountError> {
        let Some(session) = self.session.take() else { return Err(AccountError::NotSignedIn); };
        let result = (|| {
            let (endpoint, _) = self.verified_endpoint()?;
            let reply: SignedOutReply = endpoint.account_json(Route::LogoutAll, Some(&session.token), Some(b"{}".to_vec()))?;
            if !reply.signed_out { return Err(AccountError::InvalidResponse); }
            Ok(())
        })();
        match result {
            Ok(()) => Ok(AccountView::SignedOut),
            Err(AccountError::SessionExpired) => Err(AccountError::SessionExpired),
            Err(_) => Err(AccountError::LogoutUnconfirmed),
        }
    }
    pub fn change_password(&mut self, current_password: String, new_password: String) -> Result<AccountView, AccountError> {
        let current = Zeroizing::new(current_password);
        let new = Zeroizing::new(new_password);
        if !password_valid(&current) || !password_valid(&new) || *current == *new { return Err(AccountError::InvalidInput); }
        self.required_session()?;
        // Do not invalidate an existing session merely because a directory
        // lookup failed before a password request was sent.
        let (endpoint, _) = self.verified_endpoint()?;
        let session = self.session.as_ref().ok_or(AccountError::NotSignedIn)?;
        if Instant::now() >= session.expires_at { self.session = None; return Err(AccountError::SessionExpired); }
        let response = endpoint.account_json::<SignedOutReply>(Route::Password, Some(&session.token),
            Some(body(&Password { current_password: &current, new_password: &new })?));
        match response {
            Ok(reply) if reply.signed_out => { self.session = None; Ok(AccountView::SignedOut) }
            Err(error @ (AccountError::WrongPassword | AccountError::InvalidInput | AccountError::RateLimited)) => Err(error),
            Err(AccountError::SessionExpired) => { self.session = None; Err(AccountError::SessionExpired) }
            _ => {
                // An interrupted/malformed reply may follow a real rotation.
                // Drop the bearer and explicitly report unknown outcome.
                self.session = None;
                Err(AccountError::PasswordUnconfirmed)
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::{json, from_value, to_value};
    #[test]
    fn native_application_state_can_be_shared_between_blocking_tasks() {
        fn send_sync<T: Send + Sync>() {}
        send_sync::<std::sync::Arc<std::sync::Mutex<AccountClient>>>();
    }
    #[test]
    fn exact_account_wire_and_public_view_exclude_secrets() {
        let account = Identity { id: "a".repeat(32), username: "Fixture_user".into() };
        assert!(identity_valid(&account));
        let value = to_value(AccountView::SignedIn { account: account.clone(), preferred_mode: PreferredMode::Jobs }).unwrap();
        assert_eq!(value, json!({"kind":"signedIn","account":{"id":"a".repeat(32),"username":"Fixture_user"},"preferredMode":"Jobs"}));
        assert_eq!(to_value(AccountView::SignedOut).unwrap(), json!({"kind":"signedOut"}));
        let valid = json!({"account":account,"preferredMode":"Freeroam","token":"Z".repeat(43),"expiresIn":604800});
        assert!(from_value::<AuthReply>(valid.clone()).is_ok());
        let mut bad = valid;
        bad["admin"] = json!(true);
        assert!(from_value::<AuthReply>(bad).is_err());
        assert!(from_value::<Preference>(json!({"preferredMode":"Story"})).is_err());
        assert!(from_value::<MeReply>(json!({"id":"a".repeat(32),"username":"test","preferredMode":"Freeroam","token":"not-allowed"})).is_err());
    }
    #[test]
    fn strict_inputs_and_route_allowlist() {
        for invalid in ["ab"," player","user@example","a/b","øøø","player\n"] { assert!(!username_valid(invalid)); }
        assert!(username_valid("Player_123-"));
        assert!(password_valid("isolated fixture"));
        assert!(password_valid(&"š".repeat(12)));
        assert!(!password_valid("short")); assert!(!password_valid(&"x".repeat(129)));
        assert!(token_valid(&"a".repeat(43))); assert!(!token_valid(&"a/".repeat(22)));
        assert_eq!([Route::Login,Route::Register,Route::Me,Route::Preference,Route::Logout,Route::LogoutAll,Route::Password]
          .iter().map(|route| route.spec().1).collect::<Vec<_>>(),
          ["/v1/login","/v1/accounts","/v1/me","/v1/me","/v1/logout","/v1/logout-all","/v1/password"]);
    }
    #[test]
    fn fixed_error_codes_and_missing_endpoint_fail_closed() {
        let mut client = AccountClient { endpoint: Err("Community HTTPS endpoint is not configured."), session: None };
        assert_eq!(client.me(), Ok(AccountView::SignedOut));
        assert_eq!(client.login("Fixture".into(),"fixture password".into()), Err(AccountError::NotConfigured));
        assert_eq!(client.register("Fixture".into(),"fixture password".into()), Err(AccountError::NotConfigured));
        assert_eq!(client.logout(), Ok(AccountView::SignedOut));
        assert_eq!(client.logout_all(), Err(AccountError::NotSignedIn));
        assert_eq!(Route::Login.failure(StatusCode::UNAUTHORIZED).code(), "invalid_credentials");
        assert_eq!(Route::Me.failure(StatusCode::UNAUTHORIZED).code(), "session_expired");
        assert_eq!(Route::Register.failure(StatusCode::FORBIDDEN).code(), "registration_closed");
    }
}
