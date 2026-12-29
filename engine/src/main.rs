use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::Duration;

use anyhow::Context;
use rqs_lib::channel::{ChannelMessage, Message, TransferAction};
use rqs_lib::{EndpointInfo, OutboundPayload, RQS, SendInfo, Visibility};
use tokio::io::{AsyncBufReadExt, AsyncReadExt, BufReader};
use tokio::signal::unix::{SignalKind, signal};
use tokio::sync::broadcast::error::RecvError;
use tokio::sync::{broadcast, mpsc};
use tokio::time::timeout;

mod devices;
mod network;
mod protocol;
mod transfers;

use devices::Devices;
use protocol::{Command, Event, Network, PROTOCOL, Reason};
use transfers::{Output, Transfers};

const MAX_LINE: u64 = 4 * 1024 * 1024;
const NETWORK_INTERVAL: Duration = Duration::from_secs(4);
/// The UI kills an engine that takes more than 5 s to exit.
const STOP_TIMEOUT: Duration = Duration::from_secs(2);

struct Settings {
    name: String,
    download_dir: PathBuf,
}

/// The library service. Replaced as a whole when the settings change, because
/// the library reads the device name only at startup.
struct Service {
    rqs: RQS,
    send: mpsc::Sender<SendInfo>,
    messages: broadcast::Receiver<ChannelMessage>,
}

impl Service {
    async fn start(settings: &Settings, visible: bool) -> anyhow::Result<Self> {
        std::fs::create_dir_all(&settings.download_dir)
            .with_context(|| format!("Can't create {}", settings.download_dir.display()))?;
        let mut rqs = RQS::new(
            visibility(visible),
            None,
            Some(settings.download_dir.clone()),
            Some(settings.name.clone()),
        );
        let messages = rqs.message_sender.subscribe();
        let (send, _) = rqs.run().await?;
        Ok(Self {
            rqs,
            send,
            messages,
        })
    }

    fn tell(&self, id: String, action: TransferAction) {
        let _ = self.rqs.message_sender.send(ChannelMessage {
            id,
            msg: Message::Lib { action },
        });
    }

    async fn stop(&mut self) {
        // The library can hang here when Bluetooth goes away under it.
        if timeout(STOP_TIMEOUT, self.rqs.stop()).await.is_err() {
            log::warn!("The Quick Share service didn't stop in time");
        }
    }
}

struct Engine {
    settings: Settings,
    service: Service,
    transfers: Transfers,
    devices: Devices,
    discovery: Option<broadcast::Receiver<EndpointInfo>>,
    network: Network,
    out: std::sync::mpsc::Sender<Event>,
}

impl Engine {
    fn emit(&self, event: Event) {
        let _ = self.out.send(event);
    }

    fn error(&self, code: &'static str, message: impl Into<String>) {
        self.emit(Event::Error {
            code,
            message: message.into(),
        });
    }

    fn ready(&self) {
        self.emit(Event::Ready {
            protocol: PROTOCOL,
            name: self.settings.name.clone(),
            download_dir: self.settings.download_dir.clone(),
        });
        self.emit(Event::Network(self.network.clone()));
    }

    fn apply(&self, outputs: Vec<Output>) {
        for output in outputs {
            match output {
                Output::Event(event) => self.emit(event),
                Output::Library { id, action } => self.service.tell(id, action),
                Output::Remove(paths) => {
                    for path in paths {
                        if let Err(e) = std::fs::remove_file(&path)
                            && e.kind() != std::io::ErrorKind::NotFound
                        {
                            log::warn!("Can't remove {}: {e}", path.display());
                        }
                    }
                }
            }
        }
    }

    /// Returns false when the engine should exit.
    async fn command(&mut self, command: Command) -> bool {
        match command {
            Command::Discover { on } => self.discover(on),
            Command::Send {
                transfer,
                device,
                files,
            } => self.send(transfer, &device, &files).await,
            Command::Accept { transfer } => {
                let out = self.transfers.accept(&transfer);
                self.apply(out);
            }
            Command::Decline { transfer } => {
                let out = self.transfers.decline(&transfer);
                self.apply(out);
            }
            Command::Cancel { transfer } => {
                let out = self.transfers.cancel(&transfer);
                self.apply(out);
            }
            Command::SetVisibility { visible } => {
                self.transfers.visible = visible;
                self.service.rqs.change_visibility(visibility(visible));
            }
            Command::Configure { name, download_dir } => {
                return self.configure(name, download_dir).await;
            }
            Command::Quit => return false,
            Command::Unknown => self.error("bad_command", "Unknown command"),
        }
        true
    }

    fn discover(&mut self, on: bool) {
        self.service.rqs.stop_discovery();
        self.discovery = None;
        // Devices already found stay valid for `send`: the UI stops looking
        // once its user has picked one.
        if !on {
            return;
        }
        self.devices.clear();
        if !self.network.bluetooth {
            self.error(
                "bluetooth_off",
                "Bluetooth is off, so some phones won't be found",
            );
        }
        let (tx, rx) = broadcast::channel(64);
        match self.service.rqs.discovery(tx) {
            Ok(()) => self.discovery = Some(rx),
            Err(e) => self.error("internal", format!("Can't look for devices: {e}")),
        }
    }

    async fn send(&mut self, transfer: String, device: &str, files: &[PathBuf]) {
        let fail = |reason, message: &str| {
            self.emit(transfers::failed_send(transfer.clone(), reason, message));
        };
        if self.transfers.is_busy() {
            return fail(Reason::Busy, "Another transfer is running");
        }
        let Some(target) = self.devices.get(device) else {
            return fail(Reason::NotFound, "That device is no longer nearby");
        };
        let total = match transfers::check_files(files) {
            Ok(total) => total,
            Err(message) => return fail(Reason::NotFound, &message),
        };
        let bluetooth = devices::is_bluetooth(target);
        let info = SendInfo {
            id: transfer.clone(),
            name: target.name.clone().unwrap_or_default(),
            addr: match (&target.ip, &target.port) {
                (Some(ip), Some(port)) if !bluetooth => format!("{ip}:{port}"),
                _ => String::new(),
            },
            ob: OutboundPayload::Files(
                files
                    .iter()
                    .map(|f| f.to_string_lossy().into_owned())
                    .collect(),
            ),
            ble: bluetooth,
        };
        // try_send: the library stops reading this queue while it sends.
        if self.service.send.try_send(info).is_err() {
            return fail(Reason::Busy, "The previous transfer is still closing");
        }
        self.transfers.start_send(transfer, bluetooth, total);
    }

    /// Returns false when the service can't be started again.
    async fn configure(&mut self, name: Option<String>, download_dir: Option<PathBuf>) -> bool {
        if self.transfers.is_busy() {
            self.error("bad_command", "Can't change settings during a transfer");
            return true;
        }
        let name = match name.map(|n| clean_name(&n)) {
            Some(n) if n.is_empty() => {
                self.error("bad_command", "The name is empty");
                return true;
            }
            Some(n) => n,
            None => self.settings.name.clone(),
        };
        let download_dir = download_dir.unwrap_or_else(|| self.settings.download_dir.clone());
        if let Err(e) = check_download_dir(&download_dir) {
            self.error("bad_command", format!("{e:#}"));
            return true;
        }
        let discovering = self.discovery.is_some();
        self.service.stop().await;
        self.settings = Settings { name, download_dir };
        match Service::start(&self.settings, self.transfers.visible).await {
            Ok(service) => self.service = service,
            Err(e) => {
                self.error("startup", format!("{e:#}"));
                return false;
            }
        }
        self.ready();
        if discovering {
            self.discover(true);
        }
        true
    }

    async fn on_message(&mut self, message: ChannelMessage) {
        if let Message::Client(client) = &message.msg {
            let dir = &self.settings.download_dir;
            let out = self
                .transfers
                .on_library(&message.id, client, || transfers::free_bytes(dir));
            self.apply(out);
        }
    }

    async fn shutdown(&mut self) {
        if let Some(id) = self.transfers.active_id().map(str::to_owned) {
            let out = self.transfers.cancel(&id);
            self.apply(out);
            // Time for the library to tell the phone and leave its network.
            tokio::time::sleep(Duration::from_millis(500)).await;
        }
        network::remove_temporary_connections().await;
        self.service.stop().await;
    }
}

fn visibility(visible: bool) -> Visibility {
    if visible {
        Visibility::Visible
    } else {
        Visibility::Invisible
    }
}

/// The name goes into a one-byte-length field and onto other people's screens.
fn clean_name(name: &str) -> String {
    let mut clean = String::new();
    for c in name.trim().chars().filter(|c| !c.is_control()) {
        if clean.len() + c.len_utf8() > 32 {
            break;
        }
        clean.push(c);
    }
    clean
}

fn default_name(hostname: &str) -> String {
    let name = clean_name(hostname);
    if name.is_empty() {
        "Cardputer".into()
    } else {
        name
    }
}

fn check_download_dir(dir: &Path) -> anyhow::Result<()> {
    anyhow::ensure!(dir.is_absolute(), "The folder must be an absolute path");
    std::fs::create_dir_all(dir).with_context(|| format!("Can't create {}", dir.display()))?;
    rustix::fs::access(dir, rustix::fs::Access::WRITE_OK)
        .with_context(|| format!("Can't write to {}", dir.display()))
}

fn initial_settings() -> Settings {
    let mut args = std::env::args().skip(1);
    let (mut name, mut dir) = (None, None);
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--name" => name = args.next(),
            "--download-dir" => dir = args.next().map(PathBuf::from),
            other => {
                eprintln!(
                    "usage: quickshare-engine [--name NAME] [--download-dir DIR]\nunknown: {other}"
                );
                std::process::exit(2);
            }
        }
    }
    Settings {
        name: name
            .map(|n| clean_name(&n))
            .filter(|n| !n.is_empty())
            .unwrap_or_else(|| default_name(&rustix::system::uname().nodename().to_string_lossy())),
        download_dir: dir.unwrap_or_else(|| {
            PathBuf::from(std::env::var_os("HOME").unwrap_or_else(|| "/tmp".into()))
                .join("Downloads/Hopstone")
        }),
    }
}

/// Reads commands until stdin closes. A line that is too long or isn't a
/// command is reported and skipped.
async fn read_commands(tx: mpsc::Sender<Result<Command, String>>) {
    let mut stdin = BufReader::new(tokio::io::stdin());
    let mut line = Vec::new();
    loop {
        line.clear();
        match (&mut stdin)
            .take(MAX_LINE)
            .read_until(b'\n', &mut line)
            .await
        {
            Ok(0) | Err(_) => return,
            Ok(_) => {}
        }
        if line.iter().all(u8::is_ascii_whitespace) {
            continue;
        }
        let parsed = serde_json::from_slice(&line).map_err(|e| e.to_string());
        if tx.send(parsed).await.is_err() {
            return;
        }
    }
}

async fn next_device(rx: &mut Option<broadcast::Receiver<EndpointInfo>>) -> EndpointInfo {
    loop {
        match rx {
            None => std::future::pending().await,
            Some(r) => match r.recv().await {
                Ok(e) => return e,
                Err(RecvError::Lagged(_)) => {}
                Err(RecvError::Closed) => *rx = None,
            },
        }
    }
}

async fn run(out: std::sync::mpsc::Sender<Event>) -> anyhow::Result<()> {
    let settings = initial_settings();
    network::remove_temporary_connections().await;
    let service = Service::start(&settings, false).await?;
    let mut engine = Engine {
        settings,
        service,
        transfers: Transfers::default(),
        devices: Devices::default(),
        discovery: None,
        network: network::read().await,
        out,
    };
    engine.ready();

    let (command_tx, mut commands) = mpsc::channel(16);
    tokio::spawn(read_commands(command_tx));

    let (network_tx, mut networks) = mpsc::channel(1);
    tokio::spawn(async move {
        loop {
            tokio::time::sleep(NETWORK_INTERVAL).await;
            if network_tx.send(network::read().await).await.is_err() {
                return;
            }
        }
    });

    let mut terminate = signal(SignalKind::terminate())?;
    let mut interrupt = signal(SignalKind::interrupt())?;
    loop {
        tokio::select! {
            command = commands.recv() => match command {
                None => break,
                Some(Ok(command)) => if !engine.command(command).await { break },
                Some(Err(e)) => engine.error("bad_command", e),
            },
            message = engine.service.messages.recv() => match message {
                Ok(message) => engine.on_message(message).await,
                Err(RecvError::Lagged(n)) => log::warn!("Missed {n} library messages"),
                Err(RecvError::Closed) => anyhow::bail!("The Quick Share service stopped"),
            },
            endpoint = next_device(&mut engine.discovery) => {
                for event in engine.devices.update(endpoint) {
                    engine.emit(event);
                }
            }
            Some(network) = networks.recv() => if network != engine.network {
                engine.network = network;
                engine.emit(Event::Network(engine.network.clone()));
            },
            _ = terminate.recv() => break,
            _ = interrupt.recv() => break,
        }
    }
    engine.shutdown().await;
    Ok(())
}

fn main() {
    tracing_subscriber::fmt()
        .with_writer(std::io::stderr)
        .with_ansi(false)
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env().unwrap_or_else(|_| {
                tracing_subscriber::EnvFilter::new(
                    "info,mdns_sd=error,polling=error,neli=error,bluez_async=error,btleplug=error",
                )
            }),
        )
        .init();

    // A thread of its own, so a UI that is slow to read can't stall a transfer.
    let (out, events) = std::sync::mpsc::channel::<Event>();
    let writer = std::thread::spawn(move || {
        let mut stdout = std::io::stdout();
        for event in events {
            if stdout
                .write_all(event.to_line().as_bytes())
                .and_then(|()| stdout.flush())
                .is_err()
            {
                return;
            }
        }
    });

    let runtime = tokio::runtime::Builder::new_multi_thread()
        .worker_threads(2)
        .enable_all()
        .build()
        .expect("tokio runtime");
    let result = runtime.block_on(run(out.clone()));
    if let Err(e) = &result {
        log::error!("{e:#}");
        let _ = out.send(Event::Error {
            code: "startup",
            message: format!("{e:#}"),
        });
    }
    drop(out);
    // Library tasks may still hold the runtime, so don't wait for them.
    runtime.shutdown_background();
    let _ = writer.join();
    std::process::exit(if result.is_ok() { 0 } else { 1 });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn default_device_name_uses_the_hostname() {
        assert_eq!(default_name("zoe-cardputer"), "zoe-cardputer");
        assert_eq!(
            default_name("abcdefghijklmnopqrstuvwxyz0123456789"),
            "abcdefghijklmnopqrstuvwxyz012345"
        );
        assert_eq!(default_name(&"ü".repeat(20)), "ü".repeat(16));
    }

    #[test]
    fn default_device_name_falls_back_when_hostname_is_empty() {
        assert_eq!(default_name(""), "Cardputer");
        assert_eq!(default_name(" \n\t"), "Cardputer");
    }
}
