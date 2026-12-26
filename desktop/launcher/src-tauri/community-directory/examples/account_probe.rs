//! Disposable integration-test executable. It calls the exact native account
//! client used by Tauri; never prints a bearer or password. Not an IPC command,
//! not a production launcher entry point. Input goes over stdin, not argv.
use libertylink_community_directory::{AccountClient, AccountError, PreferredMode};
use serde::Deserialize;
use serde_json::json;
use std::io::{self, BufRead, Write};

#[derive(Deserialize)]
#[serde(tag = "action", rename_all = "camelCase", rename_all_fields = "camelCase", deny_unknown_fields)]
enum Operation {
    Me, Login { username: String, password: String }, Register { username: String, password: String },
    Preference { preferred_mode: PreferredMode }, Logout, LogoutAll,
    Password { current_password: String, new_password: String },
}

fn main() {
    let mut client = AccountClient::configured();
    for line in io::stdin().lock().lines() {
        let Ok(line) = line else { break };
        if line.len() > 8192 { break; }
        let operation = serde_json::from_str::<Operation>(&line);
        let result = match operation {
            Ok(Operation::Me) => client.me(),
            Ok(Operation::Login { username, password }) => client.login(username, password),
            Ok(Operation::Register { username, password }) => client.register(username, password),
            Ok(Operation::Preference { preferred_mode }) => client.set_preference(preferred_mode),
            Ok(Operation::Logout) => client.logout(),
            Ok(Operation::LogoutAll) => client.logout_all(),
            Ok(Operation::Password { current_password, new_password }) => client.change_password(current_password, new_password),
            Err(_) => Err(AccountError::InvalidInput),
        };
        let reply = match result {
            Ok(view) => json!({"ok":true,"view":view}),
            Err(error) => json!({"ok":false,"code":error.code()}),
        };
        println!("{}", reply);
        if io::stdout().flush().is_err() { break; }
    }
}
