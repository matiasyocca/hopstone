use super::*;
use rqs_lib::DeviceType;
use rqs_lib::utils::RemoteDeviceInfo;

const PLENTY: u64 = 1 << 40;

fn meta(total: u64, ack: u64, paths: &[&Path]) -> TransferMetadata {
    TransferMetadata {
        id: "lib".into(),
        source: Some(RemoteDeviceInfo {
            name: "Pixel".into(),
            device_type: DeviceType::Phone,
        }),
        pin_code: Some("1234".into()),
        payload_kind: TransferPayloadKind::Files,
        payload_preview: None,
        payload: Some(TransferPayload::Files(vec!["a.jpg".into()])),
        destination: None,
        saved_paths: Some(paths.iter().map(|p| p.display().to_string()).collect()),
        total_bytes: total,
        ack_bytes: ack,
    }
}

fn msg(
    kind: TransferKind,
    state: TransferState,
    metadata: Option<TransferMetadata>,
) -> MessageClient {
    MessageClient {
        kind,
        state: Some(state),
        metadata,
    }
}

fn result(out: &[Output]) -> (Code, Option<Reason>) {
    out.iter()
        .find_map(|o| match o {
            Output::Event(Event::Result { code, reason, .. }) => Some((*code, *reason)),
            _ => None,
        })
        .unwrap_or_else(|| panic!("no result in {out:?}"))
}

fn actions(out: &[Output]) -> Vec<TransferAction> {
    out.iter()
        .filter_map(|o| match o {
            Output::Library { action, .. } => Some(action.clone()),
            _ => None,
        })
        .collect()
}

fn incoming(t: &mut Transfers, paths: &[&Path], total: u64, free: u64) -> Vec<Output> {
    t.on_library(
        "ble-l2cap",
        &msg(
            TransferKind::Inbound,
            TransferState::WaitingForUserConsent,
            Some(meta(total, 0, paths)),
        ),
        || free,
    )
}

fn visible() -> Transfers {
    Transfers {
        visible: true,
        ..Default::default()
    }
}

#[test]
fn nothing_is_accepted_without_the_accept_command() {
    let mut t = visible();
    let out = incoming(&mut t, &[], 10, PLENTY);
    assert!(actions(&out).is_empty());
    assert!(
        matches!(&out[..], [Output::Event(Event::Request { transfer, fits: true, .. })] if transfer == "in-1")
    );
    assert_eq!(actions(&t.accept("in-1")), [TransferAction::ConsentAccept]);
    // A second accept must not reach the library.
    assert!(actions(&t.accept("in-1")).is_empty());
}

#[test]
fn requests_are_declined_while_hidden_or_busy() {
    let mut t = Transfers::default();
    let out = incoming(&mut t, &[], 10, PLENTY);
    assert_eq!(actions(&out), [TransferAction::ConsentDecline]);
    assert!(!t.is_busy());

    let mut t = visible();
    t.start_send("t1".into(), false, 10);
    let out = incoming(&mut t, &[], 10, PLENTY);
    assert_eq!(actions(&out), [TransferAction::ConsentDecline]);
    assert_eq!(t.active_id(), Some("t1"));
}

#[test]
fn a_transfer_that_does_not_fit_cannot_be_accepted() {
    let mut t = visible();
    let out = incoming(&mut t, &[], PLENTY, PLENTY);
    assert!(matches!(
        &out[..],
        [Output::Event(Event::Request { fits: false, .. })]
    ));
    let out = t.accept("in-1");
    assert_eq!(actions(&out), [TransferAction::ConsentDecline]);
    assert_eq!(result(&out), (Code::Failed, Some(Reason::NoSpace)));
    assert!(!t.is_busy());
}

#[test]
fn an_interrupted_receive_removes_only_its_own_files() {
    let dir = tempfile::tempdir().unwrap();
    let (old, new) = (dir.path().join("old"), dir.path().join("new"));
    std::fs::write(&old, "mine").unwrap();
    let mut t = visible();
    incoming(&mut t, &[&old, &new], 10, PLENTY);
    t.accept("in-1");
    let out = t.on_library(
        "ble-l2cap",
        &msg(TransferKind::Inbound, TransferState::Disconnected, None),
        || 0,
    );
    assert!(out.contains(&Output::Remove(vec![new])));
    assert_eq!(result(&out), (Code::Failed, Some(Reason::Disconnected)));
}

#[test]
fn a_finished_receive_keeps_its_files_and_the_id_can_repeat() {
    let p = Path::new("/nowhere/a.jpg");
    let mut t = visible();
    for n in 1..=2 {
        incoming(&mut t, &[p], 10, PLENTY);
        t.accept(&format!("in-{n}"));
        let out = t.on_library(
            "ble-l2cap",
            &msg(
                TransferKind::Inbound,
                TransferState::Finished,
                Some(meta(10, 10, &[p])),
            ),
            || 0,
        );
        assert!(!out.iter().any(|o| matches!(o, Output::Remove(_))));
        assert!(
            matches!(&out[..], [Output::Event(Event::Result { transfer, code: Code::Done, paths, .. })]
            if *transfer == format!("in-{n}") && paths == &[p.to_path_buf()])
        );
    }
}

#[test]
fn received_text_is_returned_not_opened() {
    let mut t = visible();
    let mut m = meta(0, 0, &[]);
    m.payload_kind = TransferPayloadKind::Url;
    m.payload = None;
    t.on_library(
        "x",
        &msg(
            TransferKind::Inbound,
            TransferState::WaitingForUserConsent,
            Some(m.clone()),
        ),
        || PLENTY,
    );
    t.accept("in-1");
    m.payload = Some(TransferPayload::Url("https://example.com".into()));
    let out = t.on_library(
        "x",
        &msg(TransferKind::Inbound, TransferState::Finished, Some(m)),
        || 0,
    );
    assert!(
        matches!(&out[..], [Output::Event(Event::Result { text: Some(s), .. })] if s == "https://example.com")
    );
}

#[test]
fn a_send_runs_to_done() {
    let mut t = Transfers::default();
    t.start_send("t1".into(), false, 100);
    let out = t.on_library(
        "t1",
        &msg(
            TransferKind::Outbound,
            TransferState::SentIntroduction,
            Some(meta(100, 0, &[])),
        ),
        || 0,
    );
    assert!(matches!(&out[..], [Output::Event(Event::Waiting { pin, .. })] if pin == "1234"));
    let sending = |ack| {
        msg(
            TransferKind::Outbound,
            TransferState::SendingFiles,
            Some(meta(100, ack, &[])),
        )
    };
    assert_eq!(t.on_library("t1", &sending(10), || 0).len(), 1);
    // Throttled.
    assert_eq!(t.on_library("t1", &sending(20), || 0).len(), 0);
    let out = t.on_library(
        "t1",
        &msg(TransferKind::Outbound, TransferState::Finished, None),
        || 0,
    );
    assert_eq!(result(&out), (Code::Done, None));
    assert!(!t.is_busy());
}

#[test]
fn a_large_bluetooth_send_without_wifi_says_so() {
    let big = BLUETOOTH_MAX_BYTES + 1;
    let run = |bluetooth: bool| {
        let mut t = Transfers::default();
        t.start_send("t1".into(), bluetooth, big);
        t.on_library(
            "t1",
            &msg(
                TransferKind::Outbound,
                TransferState::SendingFiles,
                Some(meta(big, 0, &[])),
            ),
            || 0,
        );
        result(&t.on_library(
            "t1",
            &msg(
                TransferKind::Outbound,
                TransferState::Cancelled,
                Some(meta(big, 0, &[])),
            ),
            || 0,
        ))
    };
    assert_eq!(run(true), (Code::Failed, Some(Reason::NeedsWifi)));
    assert_eq!(run(false), (Code::Cancelled, None));
}

#[test]
fn cancelling_before_the_link_is_up_still_stops_the_send() {
    let mut t = Transfers::default();
    t.start_send("t1".into(), true, 100);
    let out = t.cancel("t1");
    assert_eq!(result(&out), (Code::Cancelled, None));
    assert!(!t.is_busy());
    // The library only now gets through to the phone.
    let late = msg(
        TransferKind::Outbound,
        TransferState::SentIntroduction,
        Some(meta(100, 0, &[])),
    );
    assert_eq!(
        actions(&t.on_library("t1", &late, || 0)),
        [TransferAction::TransferCancel]
    );
    let over = msg(TransferKind::Outbound, TransferState::Cancelled, None);
    assert!(t.on_library("t1", &over, || 0).is_empty());
    assert!(t.on_library("t1", &over, || 0).is_empty());
}

#[test]
fn files_to_send_are_checked() {
    let dir = tempfile::tempdir().unwrap();
    let (a, empty) = (dir.path().join("a"), dir.path().join("empty"));
    std::fs::write(&a, "12345").unwrap();
    std::fs::write(&empty, "").unwrap();
    assert_eq!(check_files(&[a.clone(), a.clone()]), Ok(10));
    assert!(check_files(&[]).is_err());
    assert!(check_files(&[empty]).is_err());
    assert!(check_files(&[dir.path().to_path_buf()]).is_err());
    assert!(check_files(&[dir.path().join("missing")]).is_err());
    assert!(check_files(&["a".into()]).is_err());
}
