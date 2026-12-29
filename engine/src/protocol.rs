//! The messages in `docs/PROTOCOL.md`.
use std::path::PathBuf;

use serde::{Deserialize, Serialize};

pub const PROTOCOL: u32 = 1;
pub const BACKEND: &str = "quickshare";

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Direction {
    Send,
    Receive,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Code {
    Done,
    Declined,
    Cancelled,
    Failed,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Reason {
    Disconnected,
    NeedsWifi,
    NoSpace,
    NotFound,
    Busy,
}

#[derive(Debug, Clone, PartialEq, Serialize)]
#[serde(tag = "event", rename_all = "snake_case")]
pub enum Event {
    Ready {
        protocol: u32,
        name: String,
        download_dir: PathBuf,
    },
    Network(Network),
    Device {
        id: String,
        name: String,
        kind: &'static str,
        via: &'static str,
    },
    Gone {
        id: String,
    },
    Waiting {
        transfer: String,
        pin: String,
    },
    Request {
        transfer: String,
        from: String,
        kind: &'static str,
        pin: String,
        files: Vec<String>,
        bytes: u64,
        preview: Option<String>,
        free_bytes: u64,
        fits: bool,
    },
    Progress {
        transfer: String,
        direction: Direction,
        done: u64,
        total: u64,
    },
    Result {
        transfer: String,
        direction: Direction,
        code: Code,
        reason: Option<Reason>,
        message: String,
        paths: Vec<PathBuf>,
        text: Option<String>,
    },
    Error {
        code: &'static str,
        message: String,
    },
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize)]
pub struct Network {
    pub wifi: Option<String>,
    pub lan: bool,
    pub bluetooth: bool,
}

#[derive(Serialize)]
struct Line<'a> {
    backend: &'static str,
    #[serde(flatten)]
    event: &'a Event,
}

impl Event {
    pub fn to_line(&self) -> String {
        let mut line = serde_json::to_string(&Line {
            backend: BACKEND,
            event: self,
        })
        .unwrap_or_else(|e| {
            // A path that isn't UTF-8 is the only thing serde can refuse.
            format!(
                r#"{{"backend":"{BACKEND}","event":"error","code":"internal","message":"{e}"}}"#
            )
        });
        line.push('\n');
        line
    }
}

#[derive(Debug, Clone, PartialEq, Deserialize)]
#[serde(tag = "cmd", rename_all = "snake_case")]
pub enum Command {
    Discover {
        on: bool,
    },
    Send {
        transfer: String,
        device: String,
        files: Vec<PathBuf>,
    },
    Accept {
        transfer: String,
    },
    Decline {
        transfer: String,
    },
    Cancel {
        transfer: String,
    },
    SetVisibility {
        visible: bool,
    },
    Configure {
        name: Option<String>,
        download_dir: Option<PathBuf>,
    },
    Quit,
    #[serde(other)]
    Unknown,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn events_match_the_documented_example() {
        let line = Event::Progress {
            transfer: "t1".into(),
            direction: Direction::Send,
            done: 524288,
            total: 1572309,
        }
        .to_line();
        assert_eq!(
            line,
            "{\"backend\":\"quickshare\",\"event\":\"progress\",\"transfer\":\"t1\",\"direction\":\"send\",\"done\":524288,\"total\":1572309}\n"
        );
    }

    #[test]
    fn a_name_with_a_newline_stays_on_one_line() {
        let line = Event::Gone { id: "a\nb".into() }.to_line();
        assert_eq!(line.matches('\n').count(), 1);
    }

    #[test]
    fn commands_ignore_unknown_fields_and_names() {
        let c: Command = serde_json::from_str(
            r#"{"backend":"quickshare","cmd":"send","transfer":"t1","device":"d1","files":["/a"],"new":1}"#,
        )
        .unwrap();
        assert!(matches!(c, Command::Send { files, .. } if files.len() == 1));
        let c: Command = serde_json::from_str(r#"{"cmd":"dance"}"#).unwrap();
        assert_eq!(c, Command::Unknown);
        assert!(serde_json::from_str::<Command>("not json").is_err());
    }
}
