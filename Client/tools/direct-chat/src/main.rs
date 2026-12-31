//! Bindly direct chat patcher. Private use only; see AGENTS.md 5.14.
//!
//!   bindly-direct-chat install [--game <rocketleague folder>]
//!   bindly-direct-chat remove
//!   bindly-direct-chat check <TAGame.upk>     (never writes)
mod chat;
#[path = "hebnix/patch_core.rs"]
#[allow(dead_code)]
mod patch_core;
#[path = "hebnix/script_patch.rs"]
#[allow(dead_code)]
mod script_patch;
#[path = "hebnix/upk_keys.rs"]
mod upk_keys;
#[path = "hebnix/upk_package.rs"]
#[allow(dead_code)]
mod upk_package;
/// The vendored package code reports progress here.
mod job_progress {
    pub fn working(_: &str) {}
}

use sha2::{Digest, Sha256};
use std::fs::{self, File};
use std::io::Write;
use std::os::windows::fs::MetadataExt;
use std::path::{Path, PathBuf};
use std::process::{Command, ExitCode};
use upk_package::UpkPackage;

type Result<T, E = String> = std::result::Result<T, E>;

fn io<T>(path: &Path, result: std::io::Result<T>) -> Result<T> {
    result.map_err(|e| format!("{}: {e}", path.display()))
}

fn hash(bytes: &[u8]) -> String {
    Sha256::digest(bytes).iter().map(|b| format!("{b:02x}")).collect()
}

fn data_dir() -> Result<PathBuf> {
    let base = std::env::var_os("APPDATA").ok_or("APPDATA is not set")?;
    Ok(PathBuf::from(base).join("Chatter"))
}

fn ensure_closed() -> Result<()> {
    let out = Command::new("tasklist")
        .args(["/FI", "IMAGENAME eq RocketLeague.exe", "/FO", "CSV", "/NH"])
        .output()
        .map_err(|e| format!("Could not check whether Rocket League is running: {e}"))?;
    if !out.status.success() {
        return Err("Could not check whether Rocket League is running.".into());
    }
    if String::from_utf8_lossy(&out.stdout).to_ascii_lowercase().contains("rocketleague.exe") {
        return Err("Close Rocket League first.".into());
    }
    Ok(())
}

fn epic_install() -> Option<PathBuf> {
    let base = std::env::var_os("ProgramData")?;
    let manifests = PathBuf::from(base).join("Epic/EpicGamesLauncher/Data/Manifests");
    fs::read_dir(manifests).ok()?.flatten().find_map(|entry| {
        let json: serde_json::Value = serde_json::from_slice(&fs::read(entry.path()).ok()?).ok()?;
        (json["AppName"] == "Sugar").then(|| json["InstallLocation"].as_str().map(PathBuf::from))?
    })
}

fn package(game: Option<PathBuf>) -> Result<PathBuf> {
    let game = game
        .or_else(epic_install)
        .ok_or("Rocket League was not found. Pass --game <rocketleague folder>.")?;
    let path = game.join("TAGame").join("CookedPCConsole").join("TAGame.upk");
    if path.is_file() { Ok(path) } else { Err(format!("{} does not exist.", path.display())) }
}

fn exports_match(a: &UpkPackage, b: &UpkPackage, except: usize) -> bool {
    let bytes = |p: &UpkPackage, i: usize| {
        let e = &p.exports[i];
        p.image.get(e.serial_offset..e.serial_offset + e.serial_size).map(<[u8]>::to_vec)
    };
    a.names == b.names
        && a.exports.len() == b.exports.len()
        && (0..a.exports.len()).all(|i| i == except || bytes(a, i) == bytes(b, i))
}

/// The patched package, read back the way the game reads it and compared to the original.
fn patched(original: &[u8], command: &str) -> Result<Vec<u8>> {
    let mut upk = UpkPackage::from_bytes(original.to_vec())?;
    let key = upk.key_id();
    let index = chat::add(&mut upk, command)?;
    let expected = chat::script(&upk)?.1;
    let out = upk.repacked_fast()?;
    let check = UpkPackage::from_bytes_with_key(out.clone(), key)?;
    if chat::script(&check)?.1.bytes() != expected.bytes() {
        return Err("Verification failed: the command function did not survive packing.".into());
    }
    if !exports_match(&UpkPackage::from_bytes(original.to_vec())?, &check, index) {
        return Err("Verification failed: another part of the package changed.".into());
    }
    Ok(out)
}

fn new_command() -> Result<String> {
    // The game accepts commands from every program that can reach its port, so the name is a secret.
    let mut token = [0u8; 16];
    getrandom::fill(&mut token).map_err(|e| e.to_string())?;
    Ok(format!("BindlySay{}", token.iter().map(|b| format!("{b:02x}")).collect::<String>()))
}

/// Whole-file replacement: a crash leaves either the old file or the new one.
fn replace(path: &Path, bytes: &[u8]) -> Result<()> {
    let mut temp = path.as_os_str().to_owned();
    temp.push(".bindly-new");
    let temp = PathBuf::from(temp);
    let written = File::create(&temp).and_then(|mut f| f.write_all(bytes).and_then(|()| f.sync_all()));
    if let Err(e) = written.and_then(|()| fs::rename(&temp, path)) {
        let _ = fs::remove_file(&temp);
        return Err(format!("{}: {e}", path.display()));
    }
    Ok(())
}

fn install_at(live: &Path, data: &Path, closed: &dyn Fn() -> Result<()>) -> Result<()> {
    closed()?;
    let original = io(live, fs::read(live))?;
    let command = new_command()?;
    let after = patched(&original, &command)?;
    io(data, fs::create_dir_all(data))?;
    replace(&data.join("TAGame.upk.original"), &original)?;
    closed()?;
    if hash(&io(live, fs::read(live))?) != hash(&original) {
        return Err("TAGame.upk changed during the patch. Nothing was installed.".into());
    }
    let state = |size: u64, modified: u64| {
        serde_json::json!({
            "command": command, "package": live, "size": size, "modified": modified.to_string(),
            "original": hash(&original), "patched": hash(&after),
        })
        .to_string()
    };
    // Written first, so an interrupted install can still be removed. Bindly ignores size 0.
    let config = data.join("direct-chat.json");
    replace(&config, state(0, 0).as_bytes())?;
    replace(live, &after)?;
    let meta = io(live, fs::metadata(live))?;
    replace(&config, state(meta.file_size(), meta.last_write_time()).as_bytes())
}

fn remove_at(data: &Path, closed: &dyn Fn() -> Result<()>) -> Result<&'static str> {
    closed()?;
    let config = data.join("direct-chat.json");
    let backup = data.join("TAGame.upk.original");
    if !config.exists() {
        return Ok("Direct chat is not installed.");
    }
    let state: serde_json::Value =
        serde_json::from_slice(&io(&config, fs::read(&config))?).map_err(|e| e.to_string())?;
    let live = PathBuf::from(state["package"].as_str().ok_or("direct-chat.json has no package path")?);
    // An uninstalled game has nothing left to restore.
    let current = if live.exists() { io(&live, fs::read(&live))? } else { Vec::new() };
    let restored = state["patched"] == hash(&current);
    if current.is_empty() {
    } else if restored {
        let original = io(&backup, fs::read(&backup))?;
        if state["original"] != hash(&original) {
            return Err("The saved original is damaged. Verify Rocket League in its launcher instead.".into());
        }
        closed()?;
        replace(&live, &original)?;
    } else if chat::contains(&chat::script(&UpkPackage::from_bytes(current)?)?.1, chat::MARKER) {
        return Err("Another tool changed TAGame.upk after Bindly. Verify Rocket League in its launcher.".into());
    }
    io(&config, fs::remove_file(&config))?;
    if backup.exists() {
        io(&backup, fs::remove_file(&backup))?;
    }
    Ok(if restored { "Original TAGame.upk restored." } else { "A game update had already removed the patch." })
}

fn run() -> Result<String> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let args: Vec<&str> = args.iter().map(String::as_str).collect();
    match args[..] {
        ["install"] => install_at(&package(None)?, &data_dir()?, &ensure_closed),
        ["install", "--game", game] => install_at(&package(Some(game.into()))?, &data_dir()?, &ensure_closed),
        ["remove"] => return remove_at(&data_dir()?, &ensure_closed).map(Into::into),
        ["check", path] => {
            let bytes = io(Path::new(path), fs::read(path))?;
            let after = patched(&bytes, &new_command()?)?;
            return Ok(format!("Patch fits: {} -> {} bytes. Nothing was written.", bytes.len(), after.len()));
        }
        _ => return Err("Usage: bindly-direct-chat install [--game <folder>] | remove | check <TAGame.upk>".into()),
    }?;
    Ok("Direct chat installed. Start Rocket League; Bindly now sends without typing.".into())
}

fn main() -> ExitCode {
    match run() {
        Ok(message) => {
            println!("{message}");
            ExitCode::SUCCESS
        }
        Err(message) => {
            eprintln!("{message}");
            ExitCode::FAILURE
        }
    }
}

/// Needs a copy of the game's package: BINDLY_TEST_UPK=<copy of TAGame.upk> cargo test --release
#[cfg(test)]
mod tests {
    use super::*;

    fn setup(name: &str) -> (PathBuf, PathBuf, Vec<u8>) {
        let source = std::env::var("BINDLY_TEST_UPK").expect("set BINDLY_TEST_UPK to a copy of TAGame.upk");
        let dir = std::env::temp_dir().join(format!("bindly-direct-{name}-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        let live = dir.join("TAGame.upk");
        fs::copy(source, &live).unwrap();
        let original = fs::read(&live).unwrap();
        (dir, live, original)
    }
    fn state(dir: &Path) -> serde_json::Value {
        serde_json::from_slice(&fs::read(dir.join("data/direct-chat.json")).unwrap()).unwrap()
    }

    #[test]
    fn installs_once_and_restores_the_exact_original() {
        let (dir, live, original) = setup("roundtrip");
        let data = dir.join("data");
        install_at(&live, &data, &|| Ok(())).unwrap();
        let state = state(&dir);
        let after = fs::read(&live).unwrap();
        let code = chat::script(&UpkPackage::from_bytes(after.clone()).unwrap()).unwrap().1;
        for channel in ["All", "Team", "Party"] {
            let name = format!("{}{channel}\",\"Data\":", state["command"].as_str().unwrap());
            assert!(chat::contains(&code, &name));
        }
        assert_eq!(state["size"], after.len() as u64);
        assert!(install_at(&live, &data, &|| Ok(())).is_err());
        assert_eq!(hash(&fs::read(data.join("TAGame.upk.original")).unwrap()), hash(&original));
        remove_at(&data, &|| Ok(())).unwrap();
        assert_eq!(hash(&fs::read(&live).unwrap()), hash(&original));
        assert!(!data.join("direct-chat.json").exists());
        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn leaves_files_alone_when_unsafe() {
        let (dir, live, original) = setup("unsafe");
        let data = dir.join("data");
        assert!(install_at(&live, &data, &|| Err("running".into())).is_err());
        assert!(!data.exists());
        // the game starts while the patch is being built
        let calls = std::cell::Cell::new(0);
        let starts = || {
            calls.set(calls.get() + 1);
            if calls.get() > 1 { Err("running".into()) } else { Ok(()) }
        };
        assert!(install_at(&live, &data, &starts).is_err());
        assert_eq!(hash(&fs::read(&live).unwrap()), hash(&original));

        install_at(&live, &data, &|| Ok(())).unwrap();
        fs::write(data.join("TAGame.upk.original"), b"damaged").unwrap();
        let before = hash(&fs::read(&live).unwrap());
        assert!(remove_at(&data, &|| Ok(())).is_err());
        assert_eq!(hash(&fs::read(&live).unwrap()), before);
        // a game update replaced the package: keep the new file, forget the old state
        fs::write(&live, &original).unwrap();
        remove_at(&data, &|| Ok(())).unwrap();
        assert_eq!(hash(&fs::read(&live).unwrap()), hash(&original));
        // the game was uninstalled
        install_at(&live, &data, &|| Ok(())).unwrap();
        fs::remove_file(&live).unwrap();
        remove_at(&data, &|| Ok(())).unwrap();
        assert!(!live.exists() && !data.join("direct-chat.json").exists());
        fs::remove_dir_all(dir).unwrap();
    }
}
