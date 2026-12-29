//! Turns the library's transfer states into protocol events. No I/O beyond
//! asking the file system about the download folder, so it can be tested
//! without a radio.
use std::collections::HashSet;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

use rqs_lib::TransferState;
use rqs_lib::channel::{MessageClient, TransferAction, TransferKind};
use rqs_lib::hdl::info::{TransferMetadata, TransferPayload, TransferPayloadKind};

use crate::protocol::{Code, Direction, Event, Reason};

/// What the library is willing to send over Bluetooth alone.
const BLUETOOTH_MAX_BYTES: u64 = 1024 * 1024;
/// Left free on the card, so accepting a file can't fill the root file system.
const SPARE_BYTES: u64 = 32 * 1024 * 1024;
const PROGRESS_INTERVAL: Duration = Duration::from_millis(100);

#[derive(Debug, PartialEq)]
pub enum Output {
    Event(Event),
    /// Pass an action to the library for its transfer `id`.
    Library {
        id: String,
        action: TransferAction,
    },
    /// Delete what an unfinished receive left behind.
    Remove(Vec<PathBuf>),
}

#[derive(Debug)]
struct Active {
    id: String,
    /// The library's own id. Not unique: every Bluetooth receive has the same.
    library_id: String,
    direction: Direction,
    bluetooth: bool,
    accepted: bool,
    fits: bool,
    total: u64,
    done: u64,
    planned_paths: Vec<PathBuf>,
    /// Paths that didn't exist when we accepted, so they are ours to delete.
    own_paths: Vec<PathBuf>,
    last_progress: Option<Instant>,
}

#[derive(Default)]
pub struct Transfers {
    active: Option<Active>,
    /// Transfers already reported as over that the library may still be
    /// connecting; they are cancelled as soon as it speaks up.
    abandoned: HashSet<String>,
    received: u64,
    pub visible: bool,
}

impl Transfers {
    pub fn is_busy(&self) -> bool {
        self.active.is_some()
    }

    pub fn active_id(&self) -> Option<&str> {
        self.active.as_ref().map(|a| a.id.as_str())
    }

    pub fn start_send(&mut self, id: String, bluetooth: bool, total: u64) {
        self.active = Some(Active {
            library_id: id.clone(),
            id,
            direction: Direction::Send,
            bluetooth,
            accepted: false,
            fits: true,
            total,
            done: 0,
            planned_paths: vec![],
            own_paths: vec![],
            last_progress: None,
        });
    }

    pub fn accept(&mut self, id: &str) -> Vec<Output> {
        let Some(a) = self.active.as_mut().filter(|a| is_open_request(a, id)) else {
            return vec![unknown(id)];
        };
        if !a.fits {
            let library_id = a.library_id.clone();
            let mut out = vec![Output::Library {
                id: library_id,
                action: TransferAction::ConsentDecline,
            }];
            out.extend(self.finish(
                Code::Failed,
                Some(Reason::NoSpace),
                "Not enough free space",
                None,
            ));
            return out;
        }
        a.accepted = true;
        a.own_paths = a
            .planned_paths
            .iter()
            .filter(|p| p.symlink_metadata().is_err())
            .cloned()
            .collect();
        vec![Output::Library {
            id: a.library_id.clone(),
            action: TransferAction::ConsentAccept,
        }]
    }

    pub fn decline(&mut self, id: &str) -> Vec<Output> {
        let Some(a) = self.active.as_ref().filter(|a| is_open_request(a, id)) else {
            return vec![unknown(id)];
        };
        let mut out = vec![Output::Library {
            id: a.library_id.clone(),
            action: TransferAction::ConsentDecline,
        }];
        out.extend(self.finish(Code::Declined, None, "Declined", None));
        out
    }

    pub fn cancel(&mut self, id: &str) -> Vec<Output> {
        let Some(a) = self.active.as_ref().filter(|a| a.id == id) else {
            return vec![unknown(id)];
        };
        if is_open_request(a, id) {
            return self.decline(id);
        }
        let library_id = a.library_id.clone();
        if a.direction == Direction::Send {
            self.abandoned.insert(library_id.clone());
        }
        let mut out = vec![Output::Library {
            id: library_id,
            action: TransferAction::TransferCancel,
        }];
        out.extend(self.finish(Code::Cancelled, None, "Cancelled", None));
        out
    }

    pub fn on_library(
        &mut self,
        library_id: &str,
        message: &MessageClient,
        free_bytes: impl FnOnce() -> u64,
    ) -> Vec<Output> {
        let Some(state) = message.state.as_ref() else {
            return vec![];
        };
        let ended = matches!(
            state,
            TransferState::Finished
                | TransferState::Rejected
                | TransferState::Cancelled
                | TransferState::Disconnected
        );

        if self.abandoned.contains(library_id) {
            if ended {
                self.abandoned.remove(library_id);
                return vec![];
            }
            return vec![Output::Library {
                id: library_id.to_owned(),
                action: TransferAction::TransferCancel,
            }];
        }

        if message.kind == TransferKind::Inbound && *state == TransferState::WaitingForUserConsent {
            return self.on_request(library_id, message.metadata.as_ref(), free_bytes);
        }

        let Some(a) = self.active.as_mut().filter(|a| {
            a.library_id == library_id
                && (a.direction == Direction::Receive) == (message.kind == TransferKind::Inbound)
        }) else {
            return vec![];
        };
        if let Some(m) = &message.metadata {
            a.done = a.done.max(m.ack_bytes);
            if m.total_bytes > 0 {
                a.total = m.total_bytes;
            }
        }

        match state {
            TransferState::SentIntroduction => vec![Output::Event(Event::Waiting {
                transfer: a.id.clone(),
                pin: pin(message.metadata.as_ref()),
            })],
            TransferState::SendingFiles | TransferState::ReceivingFiles => {
                let due = a
                    .last_progress
                    .is_none_or(|t| t.elapsed() >= PROGRESS_INTERVAL);
                if !due {
                    return vec![];
                }
                a.last_progress = Some(Instant::now());
                vec![Output::Event(Event::Progress {
                    transfer: a.id.clone(),
                    direction: a.direction,
                    done: a.done,
                    total: a.total,
                })]
            }
            TransferState::Finished => {
                let (said, text) = match a.direction {
                    Direction::Send => ("Sent", None),
                    Direction::Receive => ("Received", text_of(message.metadata.as_ref())),
                };
                self.finish(Code::Done, None, said, text)
            }
            TransferState::Rejected => {
                self.finish(Code::Declined, None, "The other device declined", None)
            }
            // The library reports a large Bluetooth send that got no Wi-Fi
            // link as "cancelled", before any byte is sent.
            TransferState::Cancelled
                if a.direction == Direction::Send
                    && a.bluetooth
                    && a.done == 0
                    && a.last_progress.is_some()
                    && a.total > BLUETOOTH_MAX_BYTES =>
            {
                self.finish(
                    Code::Failed,
                    Some(Reason::NeedsWifi),
                    "Too large for Bluetooth, and no Wi-Fi link could be made",
                    None,
                )
            }
            TransferState::Cancelled => {
                self.finish(Code::Cancelled, None, "The other device cancelled", None)
            }
            TransferState::Disconnected => self.finish(
                Code::Failed,
                Some(Reason::Disconnected),
                "The connection was lost",
                None,
            ),
            _ => vec![],
        }
    }

    fn on_request(
        &mut self,
        library_id: &str,
        metadata: Option<&TransferMetadata>,
        free_bytes: impl FnOnce() -> u64,
    ) -> Vec<Output> {
        if self.active.is_some() || !self.visible {
            return vec![Output::Library {
                id: library_id.to_owned(),
                action: TransferAction::ConsentDecline,
            }];
        }
        let Some(m) = metadata else {
            return vec![];
        };
        self.received += 1;
        let id = format!("in-{}", self.received);
        let free = free_bytes();
        let fits = m.total_bytes.saturating_add(SPARE_BYTES) <= free;
        let (kind, files) = match (&m.payload_kind, &m.payload) {
            (TransferPayloadKind::Files, Some(TransferPayload::Files(f))) => ("files", f.clone()),
            (TransferPayloadKind::Files, _) => ("files", vec![]),
            (TransferPayloadKind::Text, _) => ("text", vec![]),
            (TransferPayloadKind::Url, _) => ("link", vec![]),
            (TransferPayloadKind::WiFi, _) => ("wifi", vec![]),
        };
        self.active = Some(Active {
            id: id.clone(),
            library_id: library_id.to_owned(),
            direction: Direction::Receive,
            bluetooth: false,
            accepted: false,
            fits,
            total: m.total_bytes,
            done: 0,
            planned_paths: m.saved_paths.iter().flatten().map(PathBuf::from).collect(),
            own_paths: vec![],
            last_progress: None,
        });
        vec![Output::Event(Event::Request {
            transfer: id,
            from: m
                .source
                .as_ref()
                .map(|s| s.name.clone())
                .unwrap_or_else(|| "Unknown device".into()),
            kind,
            pin: pin(metadata),
            files,
            bytes: m.total_bytes,
            preview: m.payload_preview.clone().filter(|p| !p.is_empty()),
            free_bytes: free,
            fits,
        })]
    }

    fn finish(
        &mut self,
        code: Code,
        reason: Option<Reason>,
        message: &str,
        text: Option<String>,
    ) -> Vec<Output> {
        let Some(a) = self.active.take() else {
            return vec![];
        };
        let mut out = vec![];
        let paths = if code == Code::Done {
            a.planned_paths
        } else {
            if !a.own_paths.is_empty() {
                out.push(Output::Remove(a.own_paths));
            }
            vec![]
        };
        out.push(Output::Event(Event::Result {
            transfer: a.id,
            direction: a.direction,
            code,
            reason,
            message: message.to_owned(),
            paths,
            text,
        }));
        out
    }
}

pub fn failed_send(transfer: String, reason: Reason, message: &str) -> Event {
    Event::Result {
        transfer,
        direction: Direction::Send,
        code: Code::Failed,
        reason: Some(reason),
        message: message.to_owned(),
        paths: vec![],
        text: None,
    }
}

/// Total size of the files to send, or why they can't be sent.
pub fn check_files(files: &[PathBuf]) -> Result<u64, String> {
    if files.is_empty() {
        return Err("No files selected".into());
    }
    let mut total = 0;
    for f in files {
        let name = || {
            f.file_name()
                .unwrap_or(f.as_os_str())
                .to_string_lossy()
                .into_owned()
        };
        if !f.is_absolute() || f.to_str().is_none() {
            return Err(format!("{} can't be sent", name()));
        }
        let meta = std::fs::File::open(f)
            .and_then(|f| f.metadata())
            .map_err(|e| format!("{}: {e}", name()))?;
        if !meta.is_file() {
            return Err(format!("{} is not a file", name()));
        }
        if meta.len() == 0 {
            return Err(format!("{} is empty", name()));
        }
        total += meta.len();
    }
    Ok(total)
}

pub fn free_bytes(dir: &Path) -> u64 {
    rustix::fs::statvfs(dir)
        .map(|s| s.f_bavail.saturating_mul(s.f_frsize))
        .unwrap_or(0)
}

fn is_open_request(a: &Active, id: &str) -> bool {
    a.id == id && a.direction == Direction::Receive && !a.accepted
}

fn unknown(id: &str) -> Output {
    Output::Event(Event::Error {
        code: "bad_command",
        message: format!("No such transfer: {id}"),
    })
}

fn pin(metadata: Option<&TransferMetadata>) -> String {
    metadata
        .and_then(|m| m.pin_code.clone())
        .unwrap_or_default()
}

fn text_of(metadata: Option<&TransferMetadata>) -> Option<String> {
    match metadata?.payload.as_ref()? {
        TransferPayload::Text(t) | TransferPayload::Url(t) => Some(t.clone()),
        TransferPayload::Wifi { ssid, password, .. } => Some(format!("{ssid}\n{password}")),
        TransferPayload::Files(_) => None,
    }
}

#[cfg(test)]
mod tests;
