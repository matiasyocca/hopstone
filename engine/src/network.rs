use std::time::Duration;

use tokio::process::Command;
use tokio::time::timeout;

use crate::protocol::Network;

/// Connections the library makes for no-network transfers. It removes them
/// itself, but not if the process is killed first, and a leftover one keeps
/// the device off its usual Wi-Fi.
const TEMPORARY: [&str; 2] = ["packet-qs-join", "packet-qs-hotspot"];

pub async fn read() -> Network {
    let (wifi, bluetooth) = tokio::join!(wifi_name(), bluetooth_on());
    Network {
        wifi,
        lan: rqs_lib::utils::local_ipv4().is_some(),
        bluetooth,
    }
}

pub async fn remove_temporary_connections() {
    let Some(names) = nmcli(&["-t", "-f", "NAME", "connection", "show"]).await else {
        return;
    };
    for name in TEMPORARY {
        if names.lines().any(|l| l == name) {
            log::info!("Removing leftover connection {name}");
            nmcli(&["connection", "delete", name]).await;
        }
    }
}

async fn wifi_name() -> Option<String> {
    parse_wifi(&nmcli(&["-t", "-f", "TYPE,STATE,CONNECTION", "device"]).await?)
}

fn parse_wifi(devices: &str) -> Option<String> {
    let name = devices
        .lines()
        .find_map(|l| l.strip_prefix("wifi:connected:"))?;
    // Terse nmcli output escapes ':' and '\' with a backslash.
    let mut out = String::new();
    let mut chars = name.chars();
    while let Some(c) = chars.next() {
        out.push(if c == '\\' {
            chars.next().unwrap_or(c)
        } else {
            c
        });
    }
    Some(out)
}

async fn bluetooth_on() -> bool {
    let powered = async {
        let session = bluer::Session::new().await.ok()?;
        session
            .default_adapter()
            .await
            .ok()?
            .is_powered()
            .await
            .ok()
    };
    matches!(
        timeout(Duration::from_secs(2), powered).await,
        Ok(Some(true))
    )
}

async fn nmcli(args: &[&str]) -> Option<String> {
    let run = Command::new("nmcli").args(args).kill_on_drop(true).output();
    let out = timeout(Duration::from_secs(5), run).await.ok()?.ok()?;
    out.status
        .success()
        .then(|| String::from_utf8_lossy(&out.stdout).into_owned())
}

#[cfg(test)]
mod tests {
    use super::parse_wifi;

    #[test]
    fn finds_the_connected_wifi() {
        let out = "ethernet:unavailable:\nwifi:connected:Home\\: 2.4\nloopback:connected (externally):lo\n";
        assert_eq!(parse_wifi(out).as_deref(), Some("Home: 2.4"));
        assert_eq!(parse_wifi("wifi:disconnected:\n"), None);
    }
}
