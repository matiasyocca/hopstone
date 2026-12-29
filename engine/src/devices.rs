//! Receivers found nearby. One phone often shows up twice, over Wi-Fi and
//! Bluetooth; the Bluetooth entry is hidden while a Wi-Fi one of the same name
//! is there, since Wi-Fi is faster and doesn't take us off the network.
use std::collections::BTreeMap;

use rqs_lib::{DeviceType, EndpointInfo};

use crate::protocol::Event;

#[derive(Default)]
pub struct Devices {
    found: BTreeMap<String, EndpointInfo>,
    shown: BTreeMap<String, Event>,
}

impl Devices {
    pub fn get(&self, id: &str) -> Option<&EndpointInfo> {
        self.found.get(id)
    }

    pub fn clear(&mut self) {
        self.found.clear();
        self.shown.clear();
    }

    pub fn update(&mut self, endpoint: EndpointInfo) -> Vec<Event> {
        let usable =
            endpoint.ble_addr.is_some() || (endpoint.ip.is_some() && endpoint.port.is_some());
        if endpoint.present == Some(true) && usable {
            self.found.insert(endpoint.id.clone(), endpoint);
        } else {
            self.found.remove(&endpoint.id);
        }

        let wanted: BTreeMap<String, Event> = self
            .found
            .values()
            .filter(|e| !(is_bluetooth(e) && self.has_wifi_twin(e)))
            .map(|e| (e.id.clone(), device_event(e)))
            .collect();
        let mut events: Vec<Event> = self
            .shown
            .keys()
            .filter(|id| !wanted.contains_key(*id))
            .map(|id| Event::Gone { id: id.clone() })
            .collect();
        events.extend(
            wanted
                .iter()
                .filter(|(id, event)| self.shown.get(*id) != Some(*event))
                .map(|(_, event)| event.clone()),
        );
        self.shown = wanted;
        events
    }

    fn has_wifi_twin(&self, endpoint: &EndpointInfo) -> bool {
        self.found
            .values()
            .any(|e| !is_bluetooth(e) && e.name == endpoint.name)
    }
}

pub fn is_bluetooth(endpoint: &EndpointInfo) -> bool {
    endpoint.ble_addr.is_some()
}

fn device_event(e: &EndpointInfo) -> Event {
    Event::Device {
        id: e.id.clone(),
        name: e.name.clone().unwrap_or_else(|| "Unknown device".into()),
        kind: match e.rtype {
            Some(DeviceType::Phone) => "phone",
            Some(DeviceType::Tablet) => "tablet",
            Some(DeviceType::Laptop) => "laptop",
            _ => "unknown",
        },
        via: if is_bluetooth(e) { "bluetooth" } else { "wifi" },
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn wifi(present: bool) -> EndpointInfo {
        EndpointInfo {
            id: "10.0.0.2:5000".into(),
            name: Some("Pixel".into()),
            ip: Some("10.0.0.2".into()),
            port: Some("5000".into()),
            rtype: Some(DeviceType::Phone),
            present: Some(present),
            ..Default::default()
        }
    }

    fn ble() -> EndpointInfo {
        EndpointInfo {
            id: "ble://Pixel".into(),
            name: Some("Pixel".into()),
            present: Some(true),
            ble_addr: Some("AA:BB".into()),
            ..Default::default()
        }
    }

    fn ids(events: &[Event]) -> Vec<String> {
        events
            .iter()
            .map(|e| match e {
                Event::Device { id, .. } => format!("+{id}"),
                Event::Gone { id } => format!("-{id}"),
                other => panic!("{other:?}"),
            })
            .collect()
    }

    #[test]
    fn wifi_replaces_bluetooth_and_bluetooth_comes_back() {
        let mut d = Devices::default();
        assert_eq!(ids(&d.update(ble())), ["+ble://Pixel"]);
        assert_eq!(ids(&d.update(ble())), Vec::<String>::new());
        assert_eq!(
            ids(&d.update(wifi(true))),
            ["-ble://Pixel", "+10.0.0.2:5000"]
        );
        assert_eq!(
            ids(&d.update(wifi(false))),
            ["-10.0.0.2:5000", "+ble://Pixel"]
        );
    }

    #[test]
    fn a_foldable_is_a_phone() {
        let foldable = EndpointInfo {
            rtype: Some(DeviceType::from_raw_value(5)),
            ..wifi(true)
        };
        let events = Devices::default().update(foldable);
        assert!(matches!(events[..], [Event::Device { kind: "phone", .. }]));
    }

    #[test]
    fn a_removal_without_details_is_gone() {
        let mut d = Devices::default();
        d.update(wifi(true));
        let bare = EndpointInfo {
            id: "10.0.0.2:5000".into(),
            ..Default::default()
        };
        assert_eq!(ids(&d.update(bare)), ["-10.0.0.2:5000"]);
    }
}
