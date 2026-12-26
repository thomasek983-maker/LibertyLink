// SPDX-License-Identifier: GPL-3.0-only
//! Fixed-origin Community directory and native account client, intentionally
//! separate from LAN, game launch, and gameplay transport.
use reqwest::{blocking::Client, redirect::Policy, Url};
use serde::{Deserialize, Serialize};
use std::{io::Read, time::Duration};
mod account;
pub use account::{AccountClient, AccountError, AccountView, Identity, PreferredMode};

const MAX_JSON: usize = 65_536;
const OFFICIAL_COMMUNITY_ORIGIN: &str = "https://144.24.204.196";
const ACTIVITIES: &[&str] = &["Jobs", "Apartments", "Garages", "Racing", "Minigames"];

#[derive(Debug, Deserialize)]
#[serde(rename_all = "camelCase")]
struct Health {
    status: String,
    service: String,
    version: u8,
    registration_open: bool,
}

#[derive(Debug, Deserialize)]
struct Servers {
    servers: Vec<CommunityServer>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct CommunityServer {
    pub id: String,
    pub name: String,
    pub description: String,
    pub mode: String,
    pub persistent: bool,
    pub campaign: bool,
    pub equal_player_access: bool,
    pub player_operators: bool,
    pub privileged_trainer: bool,
    pub planned_activities: Vec<String>,
    pub max_players: u8,
    pub online: bool,
    // Required key, but null is a legitimate offline/unknown value.
    #[serde(deserialize_with = "required_nullable")]
    pub players: Option<u8>,
    pub joinable: bool,
    pub reason: String,
}

fn required_nullable<'de, D: serde::Deserializer<'de>>(d: D) -> Result<Option<u8>, D::Error> {
    Option::<u8>::deserialize(d)
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct Directory {
    pub registration_open: bool,
    pub servers: Vec<CommunityServer>,
}

fn validated_origin(raw: &str) -> Result<Url, &'static str> {
    let url = Url::parse(raw).map_err(|_| "Community HTTPS configuration is invalid.")?;
    // Require a canonical HTTPS origin, optionally followed by a single slash.
    // In particular reject URL credentials, encoded paths, fragments and queries.
    if url.scheme() != "https"
        || url.host().is_none()
        || !url.username().is_empty()
        || url.password().is_some()
        || url.path() != "/"
        || url.query().is_some()
        || url.fragment().is_some()
        || !(raw == url.origin().ascii_serialization()
            || raw == format!("{}/", url.origin().ascii_serialization()))
    {
        return Err("Community HTTPS configuration is invalid.");
    }
    Ok(url)
}

fn bounded_text(value: &str, max: usize, allow_empty: bool) -> bool {
    (allow_empty || !value.trim().is_empty())
        && value.chars().count() <= max
        && !value.chars().any(|c| c.is_control())
}

fn validate(health: Health, directory: Servers) -> Result<Directory, &'static str> {
    let invalid = "The endpoint did not return a compatible Community directory.";
    if health.status != "ok" || health.service != "libertylink-community" || health.version != 1
        || directory.servers.len() != 1
    {
        return Err(invalid);
    }
    let s = &directory.servers[0];
    if s.id != "official-community" || s.mode != "Freeroam"
        || !s.persistent || s.campaign || !s.equal_player_access
        || s.player_operators || s.privileged_trainer
        || !(1..=4).contains(&s.max_players)
        || s.players.is_some_and(|p| p > s.max_players)
        || (!s.online && (s.players.is_some() || s.joinable))
        || (s.joinable && s.players.is_none())
        || !bounded_text(&s.name, 64, false)
        || !bounded_text(&s.description, 280, true)
        || !bounded_text(&s.reason, 280, true)
        || s.planned_activities.len() != ACTIVITIES.len()
        || !ACTIVITIES.iter().all(|activity| s.planned_activities.iter().any(|known| known.as_str() == *activity))
    {
        return Err(invalid);
    }
    Ok(Directory {
        registration_open: health.registration_open,
        servers: directory.servers,
    })
}

fn read_json<T: serde::de::DeserializeOwned>(client: &Client, url: Url) -> Result<T, &'static str> {
    let mut response = client.get(url)
        .header(reqwest::header::ACCEPT, "application/json")
        .header(reqwest::header::CACHE_CONTROL, "no-store")
        .send().map_err(|_| "Community HTTPS endpoint is unreachable or untrusted.")?;
    if response.status() != reqwest::StatusCode::OK {
        return Err("Community endpoint did not return a successful directory response.");
    }
    if response.content_length().is_some_and(|len| len > MAX_JSON as u64) {
        return Err("Community response exceeded the size limit.");
    }
    if !response.headers().get(reqwest::header::CONTENT_TYPE)
        .and_then(|value| value.to_str().ok())
        .is_some_and(|value| value.split(';').next().is_some_and(|media| media.trim().eq_ignore_ascii_case("application/json")))
    {
        return Err("Community endpoint did not return JSON.");
    }
    let mut body = Vec::new();
    (&mut response).take((MAX_JSON + 1) as u64).read_to_end(&mut body)
        .map_err(|_| "Community response could not be read.")?;
    if body.len() > MAX_JSON {
        return Err("Community response exceeded the size limit.");
    }
    serde_json::from_slice(&body).map_err(|_| "Community endpoint did not return a compatible directory.")
}

// Initialized by the operator-configured native application. Neither the
// directory nor the webview supplies a URL, route, credentials or transport.
struct Endpoint {
    origin: Url,
    client: Client,
}

impl Endpoint {
    fn selected_origin(config: Result<String, std::env::VarError>) -> Result<Url, &'static str> {
        let raw = match config {
            Ok(value) if value.is_empty() => return Err("Community HTTPS endpoint is not configured."),
            Ok(value) => value,
            Err(std::env::VarError::NotPresent) => OFFICIAL_COMMUNITY_ORIGIN.to_owned(),
            Err(_) => return Err("Community HTTPS configuration is invalid."),
        };
        validated_origin(&raw)
    }
    fn configured() -> Result<Self, &'static str> {
        let origin = Self::selected_origin(std::env::var("LL_COMMUNITY_ORIGIN"))?;
        let client = Client::builder()
            .redirect(Policy::none())
            .no_proxy()
            .referer(false)
            .connect_timeout(Duration::from_secs(3))
            .timeout(Duration::from_secs(8))
            .https_only(true)
            .min_tls_version(reqwest::tls::Version::TLS_1_2)
            .build().map_err(|_| "Could not initialize the secure Community client.")?;
        Ok(Self { origin, client })
    }

    fn directory(&self) -> Result<Directory, &'static str> {
        // Always public GET requests; never forward credentials or links
        // from a remote payload.
        let health = read_json(&self.client, self.origin.join("/health").map_err(|_| "Invalid Community URL.")?)?;
        let directory = read_json(&self.client, self.origin.join("/v1/servers").map_err(|_| "Invalid Community URL.")?)?;
        validate(health, directory)
    }
}

/// Standalone no-argument directory probe. The actual launcher uses the
/// account client's immutable, operator-configured Endpoint for both paths.
pub fn read_configured_directory() -> Result<Directory, &'static str> {
    Endpoint::configured()?.directory()
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::{json, Value};

    fn health() -> Health {
        serde_json::from_value(json!({"status":"ok","service":"libertylink-community","version":1,"registrationOpen":false})).unwrap()
    }
    fn server() -> Value {
        json!({"id":"official-community","name":"LibertyLink Community","description":"Official community server","mode":"Freeroam","persistent":true,"campaign":false,"equalPlayerAccess":true,"playerOperators":false,"privilegedTrainer":false,"plannedActivities":["Jobs","Apartments","Garages","Racing","Minigames"],"maxPlayers":4,"online":false,"players":null,"joinable":false,"reason":"Public gameplay transport is not yet verified"})
    }
    fn checked(s: Value) -> Result<Directory, &'static str> {
        let directory = serde_json::from_value(json!({"servers":[s]})).map_err(|_| "invalid")?;
        validate(health(), directory)
    }
    #[test]
    fn exact_https_origin() {
        for good in ["https://example.test", "https://example.test:8443/", "https://127.0.0.1:8443"] {
            assert!(validated_origin(good).is_ok(), "{good}");
        }
        for bad in ["http://example.test", "https://user:pass@example.test", "https://example.test/admin", "https://example.test/?q=1", "https://example.test/#secret", "https://example.test/../", "https://example.test:443", " https://example.test"] {
            assert!(validated_origin(bad).is_err(), "{bad}");
        }
    }
    #[test]
    fn official_origin_and_explicit_override_are_fail_closed() {
        assert_eq!(Endpoint::selected_origin(Err(std::env::VarError::NotPresent)).unwrap().as_str(), "https://144.24.204.196/");
        assert_eq!(Endpoint::selected_origin(Ok("https://fixture.invalid".to_owned())).unwrap().host_str(), Some("fixture.invalid"));
        assert!(Endpoint::selected_origin(Ok("".to_owned())).is_err());
        assert!(Endpoint::selected_origin(Ok("http://fixture.invalid".to_owned())).is_err());
    }
    #[test]
    fn honest_offline_directory() {
        let d = checked(server()).unwrap();
        assert!(!d.registration_open);
        assert_eq!(d.servers[0].players, None);
        assert!(!d.servers[0].joinable);
    }
    #[test]
    fn rejects_story_admin_contradictions_and_missing_fields() {
        for (field, value) in [
            ("campaign", json!(true)), ("playerOperators", json!(true)),
            ("privilegedTrainer", json!(true)), ("equalPlayerAccess", json!(false)),
            ("mode", json!("Story")), ("persistent", json!(false)), ("joinable", json!(true)),
            ("players", json!(1)), ("maxPlayers", json!(8)), ("id", json!("lan")),
        ] {
            let mut s = server(); s[field] = value;
            assert!(checked(s).is_err(), "{field}");
        }
        let mut s = server(); s.as_object_mut().unwrap().remove("players");
        assert!(checked(s).is_err());
    }
    #[test]
    fn online_is_merely_reported_not_a_launch_command() {
        let mut s = server(); s["online"] = json!(true); s["players"] = json!(2); s["joinable"] = json!(true);
        let d = checked(s).unwrap();
        assert!(d.servers[0].joinable);
        assert_eq!(d.servers[0].players, Some(2));
    }
}
