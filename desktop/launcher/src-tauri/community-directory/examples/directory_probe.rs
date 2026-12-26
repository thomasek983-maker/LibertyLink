//! Local integration-test executable; not exposed as a launcher command.
fn main() {
    match libertylink_community_directory::read_configured_directory() {
        Ok(result) => println!("{}", serde_json::to_string(&result).unwrap()),
        Err(error) => { eprintln!("{error}"); std::process::exit(1); }
    }
}
