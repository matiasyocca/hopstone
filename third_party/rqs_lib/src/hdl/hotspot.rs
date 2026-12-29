//! Hosting a Wi-Fi network for the send-side bandwidth upgrade (dynamic role
//! switch): when the phone and PC share no LAN, the phone asks the *sender* to
//! host the upgraded medium — exactly what Quick Share for Windows does. We
//! bring up a NetworkManager hotspot (`shared` mode gives us DHCP/NAT at the
//! gateway address), hand its credentials to the phone over the BLE channel,
//! and tear it down when the transfer ends.
use std::net::Ipv4Addr;

use rand::RngExt;
use tokio::process::Command;

const CON_NAME: &str = "packet-qs-hotspot";
/// Fixed listener port on the hotspot, so a firewall rule can be added once:
/// `sudo firewall-cmd --zone=nm-shared --add-port=61812/tcp`
pub const HOTSPOT_TCP_PORT: u16 = 61812;

/// A live hotspot; dropping it tears the network down (and NetworkManager
/// then reconnects the interface to its previous network).
pub struct HotspotGuard {
    pub ssid: String,
    pub password: String,
    pub gateway: Ipv4Addr,
    pub frequency: i32,
}

impl std::fmt::Debug for HotspotGuard {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        // Never print the password.
        f.debug_struct("HotspotGuard")
            .field("ssid", &self.ssid)
            .field("gateway", &self.gateway)
            .field("frequency", &self.frequency)
            .finish_non_exhaustive()
    }
}

impl Drop for HotspotGuard {
    fn drop(&mut self) {
        // Best-effort: `delete` also deactivates an active connection.
        let _ = std::process::Command::new("nmcli")
            .args(["connection", "delete", CON_NAME])
            .output();
        info!("Hotspot: '{}' torn down", self.ssid);
    }
}

const JOIN_CON_NAME: &str = "packet-qs-join";

/// A temporary membership of a peer-hosted network (the phone's Wi-Fi Direct
/// group / hotspot); dropping it leaves that network and restores the previous
/// Wi-Fi connection.
pub struct JoinGuard {
    ssid: String,
    prior: Option<String>,
}

impl std::fmt::Debug for JoinGuard {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("JoinGuard")
            .field("ssid", &self.ssid)
            .finish_non_exhaustive()
    }
}

impl Drop for JoinGuard {
    fn drop(&mut self) {
        let _ = std::process::Command::new("nmcli")
            .args(["connection", "delete", JOIN_CON_NAME])
            .output();
        if let Some(prior) = &self.prior {
            let _ = std::process::Command::new("nmcli")
                .args(["connection", "up", prior])
                .output();
        }
        info!("Join: left '{}'", self.ssid);
    }
}

/// Bands the Wi-Fi adapter can use, as far as NetworkManager knows. `None`
/// means unknown; an unknown band counts as supported, so an adapter we can't
/// read is offered every medium rather than being held back.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct WifiBands {
    five_ghz: Option<bool>,
    six_ghz: Option<bool>,
}

impl WifiBands {
    /// Parses `nmcli -t -f WIFI-PROPERTIES device show <ifname>`. Older
    /// NetworkManager has no 6GHZ line, and prints "unknown" for a driver that
    /// doesn't report its bands.
    fn parse(properties: &str) -> Self {
        let band = |key: &str| {
            properties
                .lines()
                .find_map(|l| l.strip_prefix("WIFI-PROPERTIES.")?.strip_prefix(key))
                .and_then(|v| match v.trim() {
                    "yes" => Some(true),
                    "no" => Some(false),
                    _ => None,
                })
        };
        Self {
            five_ghz: band("5GHZ:"),
            six_ghz: band("6GHZ:"),
        }
    }

    pub fn supports_5_ghz(&self) -> bool {
        self.five_ghz.unwrap_or(true)
    }

    pub fn supports_6_ghz(&self) -> bool {
        self.six_ghz.unwrap_or(true)
    }

    /// Whether the adapter can join a network the peer hosts at `frequency`
    /// (MHz). Peers may leave the frequency out (-1), which rules nothing out.
    pub fn can_join(&self, frequency: i32) -> bool {
        match frequency {
            4900..=5924 => self.supports_5_ghz(),
            5925..=7125 => self.supports_6_ghz(),
            _ => true,
        }
    }
}

/// Reads the bands of the adapter `join_wifi` would use. Bounded, because the
/// peer is waiting on our connection request while we ask.
pub async fn wifi_bands() -> WifiBands {
    let query = async {
        let ifname = wifi_ifname().await?;
        nmcli(&["-t", "-f", "WIFI-PROPERTIES", "device", "show", &ifname]).await
    };
    match tokio::time::timeout(std::time::Duration::from_secs(2), query).await {
        Ok(Ok(properties)) => {
            let bands = WifiBands::parse(&properties);
            debug!("Wi-Fi bands: {bands:?}");
            bands
        }
        Ok(Err(e)) => {
            debug!("Wi-Fi bands unknown: {e}");
            WifiBands::default()
        }
        Err(_) => {
            debug!("Wi-Fi bands unknown: nmcli timed out");
            WifiBands::default()
        }
    }
}

async fn wifi_ifname() -> Result<String, anyhow::Error> {
    nmcli(&["-t", "-f", "DEVICE,TYPE", "device"])
        .await?
        .lines()
        .find_map(|l| l.strip_suffix(":wifi").map(str::to_owned))
        .ok_or_else(|| anyhow::anyhow!("no Wi-Fi interface"))
}

/// Joins a peer-hosted Wi-Fi network (the phone's Wi-Fi Direct group appears
/// as a WPA2 AP) and waits for an address. Takes the Wi-Fi interface off its
/// current network for the duration; the guard restores it on drop.
pub async fn join_wifi(ssid: &str, password: &str) -> Result<JoinGuard, anyhow::Error> {
    let ifname = wifi_ifname().await?;

    // Remember the current Wi-Fi connection so it can be restored afterwards.
    let suffix = format!(":{ifname}");
    let prior = nmcli(&["-t", "-f", "NAME,DEVICE", "connection", "show", "--active"])
        .await
        .ok()
        .and_then(|out| {
            out.lines()
                .find_map(|l| l.strip_suffix(suffix.as_str()).map(str::to_owned))
        });

    let _ = nmcli(&["connection", "delete", JOIN_CON_NAME]).await;

    // Create a profile directly instead of `device wifi connect`: the latter
    // checks NetworkManager's cached scan list and fails with "No network with
    // SSID ... found" even with `hidden yes` when a freshly spawned phone AP
    // hasn't landed in a scan yet (and rapid `rescan` calls get rejected by
    // wpa_supplicant). Adding a hidden=yes profile hands `scan_ssid=1` straight
    // to wpa_supplicant so it actively probes and associates immediately.
    nmcli(&[
        "connection",
        "add",
        "type",
        "wifi",
        "con-name",
        JOIN_CON_NAME,
        "ifname",
        &ifname,
        "ssid",
        ssid,
        "wifi-sec.key-mgmt",
        "wpa-psk",
        "wifi-sec.psk",
        password,
        "802-11-wireless.hidden",
        "yes",
        "802-11-wireless.powersave",
        "2",
        "connection.autoconnect",
        "no",
        "ipv6.method",
        "disabled",
    ])
    .await?;

    let guard = JoinGuard {
        ssid: ssid.to_string(),
        prior,
    };

    // The phone's AP beacon can lag the BLE offer by a fraction of a second;
    // retry activation once if the first attempt misses it.
    let mut last_err = None;
    for attempt in 1..=2u8 {
        match nmcli(&["--wait", "12", "connection", "up", JOIN_CON_NAME]).await {
            Ok(_) => {
                last_err = None;
                break;
            }
            Err(e) => {
                debug!("Join: attempt {attempt} to activate '{ssid}' failed: {e}");
                last_err = Some(e);
                if attempt < 2 {
                    tokio::time::sleep(std::time::Duration::from_millis(600)).await;
                }
            }
        }
    }
    if let Some(e) = last_err {
        drop(guard); // deletes profile and restores the prior connection
        anyhow::bail!("couldn't join '{ssid}': {e}");
    }

    // Confirm an IPv4 address (DHCP from the phone) and log the Wi-Fi link rate.
    for _ in 0..25 {
        if let Ok(out) = nmcli(&["-g", "IP4.ADDRESS", "device", "show", &ifname]).await {
            if out
                .split('/')
                .next()
                .and_then(|s| s.trim().parse::<Ipv4Addr>().ok())
                .is_some()
            {
                let link = Command::new("iw")
                    .args(["dev", &ifname, "link"])
                    .output()
                    .await
                    .ok()
                    .map(|o| {
                        String::from_utf8_lossy(&o.stdout)
                            .lines()
                            .filter(|l| {
                                l.contains("freq:")
                                    || l.contains("signal:")
                                    || l.contains("bitrate:")
                            })
                            .map(str::trim)
                            .collect::<Vec<_>>()
                            .join(", ")
                    })
                    .unwrap_or_default();
                if link.is_empty() {
                    info!("Join: on '{ssid}'");
                } else {
                    info!("Join: on '{ssid}' ({link})");
                }
                return Ok(guard);
            }
        }
        tokio::time::sleep(std::time::Duration::from_millis(400)).await;
    }
    drop(guard);
    anyhow::bail!("joined '{ssid}' but got no address")
}

async fn nmcli(args: &[&str]) -> Result<String, anyhow::Error> {
    let out = Command::new("nmcli").args(args).output().await?;
    if !out.status.success() {
        anyhow::bail!(
            "nmcli {args:?} failed: {}",
            String::from_utf8_lossy(&out.stderr).trim()
        );
    }
    Ok(String::from_utf8_lossy(&out.stdout).into_owned())
}

/// Brings up a WPA2 hotspot on the Wi-Fi interface and returns its live
/// credentials. Single-channel radios are taken off their current network for
/// the duration; NetworkManager reconnects them after teardown.
pub async fn start_hotspot() -> Result<HotspotGuard, anyhow::Error> {
    let ifname = wifi_ifname().await?;

    // Scoped: ThreadRng is !Send and must not live across an await.
    let (ssid, password) = {
        let mut rng = rand::rng();
        let suffix: String = (0..2)
            .map(|_| rng.sample(rand::distr::Alphanumeric) as char)
            .collect();
        let password: String = (0..12)
            .map(|_| rng.sample(rand::distr::Alphanumeric) as char)
            .collect();
        // P2P-style name; the phone treats it as the group to join.
        (format!("DIRECT-{suffix}-packet"), password)
    };

    // Drop any stale instance, then bring the hotspot up. 2.4GHz for reach and
    // because every client supports it.
    let _ = nmcli(&["connection", "delete", CON_NAME]).await;
    nmcli(&[
        "device", "wifi", "hotspot", "ifname", &ifname, "con-name", CON_NAME, "ssid", &ssid,
        "band", "bg", "password", &password,
    ])
    .await?;

    // Our address on the hotspot (the DHCP gateway) appears once activation
    // completes.
    let mut gateway = None;
    for _ in 0..20 {
        if let Ok(out) = nmcli(&["-g", "IP4.ADDRESS", "device", "show", &ifname]).await {
            if let Some(ip) = out
                .split('/')
                .next()
                .and_then(|s| s.trim().parse::<Ipv4Addr>().ok())
            {
                gateway = Some(ip);
                break;
            }
        }
        tokio::time::sleep(std::time::Duration::from_millis(300)).await;
    }
    let Some(gateway) = gateway else {
        let _ = nmcli(&["connection", "delete", CON_NAME]).await;
        anyhow::bail!("hotspot came up without an IPv4 gateway");
    };

    // Operating frequency (MHz) for the credentials; best-effort.
    let mut frequency = 2437;
    if let Ok(o) = Command::new("iw")
        .args(["dev", &ifname, "info"])
        .output()
        .await
    {
        let s = String::from_utf8_lossy(&o.stdout).into_owned();
        if let Some(pos) = s.find(" MHz") {
            let head = &s[..pos];
            if let Some(start) = head.rfind(|c: char| !c.is_ascii_digit()) {
                if let Ok(f) = head[start + 1..].parse::<i32>() {
                    frequency = f;
                }
            }
        }
    }

    info!(
        "Hotspot: '{ssid}' up on {ifname}, gateway {gateway}, freq {frequency} MHz. If the phone \
         joins but can't connect, allow the port once: sudo firewall-cmd --zone=nm-shared \
         --add-port={HOTSPOT_TCP_PORT}/tcp"
    );

    Ok(HotspotGuard {
        ssid,
        password,
        gateway,
        frequency,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn properties(five: &str, six: Option<&str>) -> String {
        let mut s = format!(
            "WIFI-PROPERTIES.WEP:yes\nWIFI-PROPERTIES.WPA2:yes\nWIFI-PROPERTIES.AP:yes\n\
             WIFI-PROPERTIES.2GHZ:yes\nWIFI-PROPERTIES.5GHZ:{five}\n"
        );
        if let Some(six) = six {
            s.push_str(&format!("WIFI-PROPERTIES.6GHZ:{six}\n"));
        }
        s
    }

    #[test]
    fn a_2_4_ghz_adapter_joins_only_2_4_ghz() {
        let bands = WifiBands::parse(&properties("no", Some("no")));
        assert!(!bands.supports_5_ghz());
        assert!(!bands.supports_6_ghz());
        assert!(bands.can_join(2437));
        assert!(!bands.can_join(5180));
        assert!(!bands.can_join(5745));
        assert!(!bands.can_join(5955));
    }

    #[test]
    fn a_dual_band_adapter_joins_5_but_not_6_ghz() {
        let bands = WifiBands::parse(&properties("yes", Some("no")));
        assert!(bands.supports_5_ghz());
        assert!(bands.can_join(5745));
        assert!(bands.can_join(5885));
        assert!(!bands.can_join(5955));
    }

    #[test]
    fn unknown_bands_rule_nothing_out() {
        for bands in [
            WifiBands::default(),
            WifiBands::parse(""),
            WifiBands::parse(&properties("unknown", Some("unknown"))),
        ] {
            assert!(bands.supports_5_ghz());
            assert!(bands.supports_6_ghz());
            assert!(bands.can_join(5745));
            assert!(bands.can_join(6115));
        }
        // NetworkManager without the 6GHZ property.
        let older = WifiBands::parse(&properties("no", None));
        assert!(!older.supports_5_ghz());
        assert!(older.supports_6_ghz());
    }

    #[test]
    fn an_offer_without_a_frequency_is_still_tried() {
        let bands = WifiBands::parse(&properties("no", Some("no")));
        assert!(bands.can_join(-1));
        assert!(bands.can_join(0));
    }
}
