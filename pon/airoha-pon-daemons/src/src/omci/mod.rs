// SPDX-License-Identifier: GPL-2.0-only

//! ITU-T OMCI state machine, MIB, control plane, and data-path backend.
//!
//! The `airoha-xpon` kernel driver owns the XGTC, PLOAM, and BEN state machines.
//! Each OMCI request passes through `protocol` decoding, `mib` state updates,
//! and service graph generation. `backend` then applies the complete GEM/T-CONT
//! path table to the kernel, while `control` publishes the same state snapshot.

mod backend;
mod config;
mod control;
mod mib;
mod protocol;
mod provisioning;
mod schema;
mod security;

use std::collections::VecDeque;
use std::io;
use std::path::Path;

use self::backend::DataPathBackend;
use self::control::{start_server, StatusHub};
use self::mib::Mib;
use self::protocol::{Request, Response};
use crate::transport::{line_is_down, PacketSocket, PACKET_OUTGOING};

const RECEIVE_BUFFER_LEN: usize = 2048;
const RESPONSE_CACHE_SIZE: usize = 32;

pub use self::config::IdentityConfig;

fn loid_status_name(class_id: u16, status: u8) -> &'static str {
    // Q/CT 2360-2011 LOID authentication and G.988 ONU-G credentials status.
    match status {
        0 if class_id == mib::CLASS_ONU_G => "pending",
        0 => "not-authenticated",
        1 => "accepted",
        2 => "loid-not-found",
        3 => "password-mismatch",
        4 => "loid-conflict",
        _ => "reserved-status",
    }
}

#[derive(Clone)]
struct CachedResponse {
    // Receive-only trailer bytes are not part of the baseline request.
    request: Vec<u8>,
    response: Response,
}

fn cache_lookup(cache: &VecDeque<CachedResponse>, frame: &[u8]) -> Option<Response> {
    cache
        .iter()
        .find(|entry| entry.request == frame)
        .map(|entry| entry.response.clone())
}

fn cache_insert(
    cache: &mut VecDeque<CachedResponse>,
    request: &Request<'_>,
    frame: &[u8],
    response: &Response,
) {
    // The OLT may replay the same provisioning sequence after MIB Reset.
    // Retain the reset response itself so a retry cannot undo the new MIB.
    if request.action == protocol::ACTION_MIB_RESET
        && response.result() == Some(protocol::RESULT_SUCCESS)
    {
        cache.clear();
    } else if cache.len() == RESPONSE_CACHE_SIZE {
        cache.pop_front();
    }
    cache.push_back(CachedResponse {
        request: frame.to_vec(),
        response: response.clone(),
    });
}

pub fn run_agent(
    interface: &str,
    mut identity: IdentityConfig,
    control_socket: &Path,
) -> io::Result<()> {
    let loid_configured = !identity.loid.is_empty();
    let omcc_version = identity.omcc_version;
    let disable_enhanced_security = identity.disable_enhanced_security;
    let mut backend = DataPathBackend::for_omci_interface(interface, identity.alloc_id_timeout)?;
    if let Some(serial) = backend.active_serial_number()? {
        identity.serial_number = serial.to_vec();
    }
    let mut mib = Mib::from_identity(&identity);
    let socket = PacketSocket::open(interface)?;
    let status = StatusHub::new(interface, loid_configured);
    let initial_provisioning = mib.provisioning_snapshot();
    backend.reconcile(&initial_provisioning);
    status.record_provisioning(
        initial_provisioning,
        mib.data_path_graph(),
        backend.status(),
    );
    let _control_server = start_server(control_socket, status.clone())?;
    let mut receive_buffer = [0u8; RECEIVE_BUFFER_LEN];
    let mut cache = VecDeque::<CachedResponse>::with_capacity(RESPONSE_CACHE_SIZE);

    println!(
        "OMCI agent started: interface={} control_socket={} loid_configured={} omcc_version=0x{:02x} disable_enhanced_security={}",
        interface,
        control_socket.display(),
        loid_configured,
        omcc_version,
        disable_enhanced_security
    );

    loop {
        if let Some(interval) = backend.recheck_interval() {
            match socket.wait_readable(interval) {
                Ok(true) => {}
                Ok(false) => {
                    // The kernel may have applied deferred paths since the last OMCI request.
                    let provisioning = mib.provisioning_snapshot();
                    backend.reconcile(&provisioning);
                    status.record_provisioning(
                        provisioning,
                        mib.data_path_graph(),
                        backend.status(),
                    );
                    continue;
                }
                Err(error) if error.kind() == io::ErrorKind::Interrupted => continue,
                Err(error) => return Err(error),
            }
        }
        let received = match socket.receive(&mut receive_buffer) {
            Ok(frame) => frame,
            Err(error) if error.kind() == io::ErrorKind::Interrupted => continue,
            Err(error) => {
                status.record_transport_error(&error);
                if line_is_down(&error) && socket.interface_present() {
                    // Retransmissions never span a line down; the MIB itself is retained.
                    cache.clear();
                    continue;
                }
                return Err(error);
            }
        };
        if received.packet_type == PACKET_OUTGOING {
            continue;
        }

        let request = match Request::parse(received.bytes) {
            Ok(request) => request,
            Err(error) => {
                status.record_parse_error(&error.to_string());
                continue;
            }
        };
        if status.record_rx(&request) {
            cache.clear();
        }

        let cache_key = request.cache_key(received.bytes);
        let (response, retransmission, attribute_value_changes) = match cache_lookup(
            &cache, cache_key,
        ) {
            Some(response) => (response, true, Vec::new()),
            None => {
                if let Some(serial) = backend.active_serial_number()? {
                    mib.set_onu_serial(serial);
                }
                let response = mib.dispatch(&request);
                if let Some(code) = mib.loid_status_update(&request, &response) {
                    let meaning = loid_status_name(request.class_id, code);
                    status.record_authentication_status(code, meaning);
                    println!(
                        "OMCI LOID authentication result: class={} rx_bytes={} status={} meaning={} loid_configured={}",
                        request.class_id, received.bytes.len(), code, meaning, loid_configured
                    );
                }
                if let Some(msk) = mib.take_pending_master_session_key() {
                    let install_result = backend.install_master_session_key(&msk);
                    let installed = install_result.is_ok();
                    mib.complete_master_session_key_install(installed);
                    match install_result {
                        Ok(()) => println!("OMCI enhanced security authentication: accepted"),
                        Err(error) => println!(
                            "OMCI enhanced security authentication: kernel key install failed: {error}"
                        ),
                    }
                }
                let attribute_value_changes = mib.take_attribute_value_changes();
                let provisioning = mib.provisioning_snapshot();
                backend.reconcile(&provisioning);
                status.record_provisioning(provisioning, mib.data_path_graph(), backend.status());
                cache_insert(&mut cache, &request, cache_key, &response);
                (response, false, attribute_value_changes)
            }
        };

        if let Err(error) = socket.send(response.as_bytes()) {
            status.record_transport_error(&error);
            if line_is_down(&error) {
                cache.clear();
                continue;
            }
            return Err(error);
        }
        let result = response.result();
        status.record_tx(&request, result, retransmission);

        for change in attribute_value_changes {
            let notification = Response::attribute_value_change(
                0,
                change.class_id,
                change.entity_id,
                change.attribute_mask,
                &change.value,
            )
            .expect("MIB attribute value change fits a baseline OMCI PDU");
            if let Err(error) = socket.send(notification.as_bytes()) {
                status.record_transport_error(&error);
                if line_is_down(&error) {
                    cache.clear();
                    break;
                }
                return Err(error);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_a_successful_mib_reset_expires_earlier_responses() {
        let mut cache = VecDeque::new();
        let mut mib = Mib::from_identity(&IdentityConfig::default());
        let mut frame = [0; 44];
        frame[..8].copy_from_slice(&[0, 1, 0x44, 10, 0, 84, 0, 1]);
        let create = frame;
        let request = Request::parse(&create).unwrap();
        cache_insert(&mut cache, &request, &create, &mib.dispatch(&request));
        for (mt, expected) in [(0x2f, 2), (0x4f, 0)] {
            frame[..8].copy_from_slice(&[0, 2, mt, 10, 0, 2, 0, 0]);
            let request = Request::parse(&frame).unwrap();
            let response = mib.dispatch(&request);
            assert_eq!(response.result(), Some(expected));
            cache_insert(&mut cache, &request, &frame, &response);
            assert_eq!(cache_lookup(&cache, &create).is_some(), expected != 0);
            assert_eq!(cache_lookup(&cache, &frame), Some(response));
        }
    }

    #[test]
    fn extended_retransmission_cannot_replay_an_earlier_verdict() {
        let mut cache = VecDeque::new();
        let mut mib = Mib::from_identity(&IdentityConfig::default());
        let mut apply = |frame: &[u8]| {
            let request = Request::parse(frame).unwrap();
            let key = request.cache_key(frame);
            if cache_lookup(&cache, key).is_some() {
                return None;
            }
            let response = mib.dispatch(&request);
            cache_insert(&mut cache, &request, key, &response);
            mib.loid_status_update(&request, &response)
        };
        let accepted = [0, 1, 0x48, 11, 1, 0, 0, 0, 0, 3, 0, 0x10, 1, 1, 2, 3, 4];
        let mut rejected = accepted;
        rejected[1] = 2;
        rejected[12] = 3;
        assert_eq!(apply(&accepted), Some(1));
        assert_eq!(apply(&rejected), Some(3));
        assert_eq!(apply(&accepted[..13]), None);
        rejected[12] = 1;
        assert_eq!(apply(&rejected), Some(1));
    }

    #[test]
    fn loid_status_distinguishes_indeterminate_from_failure() {
        assert_eq!(loid_status_name(mib::CLASS_ONU_G, 0), "pending");
        assert_eq!(
            loid_status_name(mib::CLASS_CTC_LOID_AUTH, 0),
            "not-authenticated"
        );
        for class_id in [mib::CLASS_ONU_G, mib::CLASS_CTC_LOID_AUTH] {
            assert_eq!(loid_status_name(class_id, 1), "accepted");
            assert_eq!(loid_status_name(class_id, 2), "loid-not-found");
            assert_eq!(loid_status_name(class_id, 3), "password-mismatch");
            assert_eq!(loid_status_name(class_id, 4), "loid-conflict");
            assert_eq!(loid_status_name(class_id, 5), "reserved-status");
        }
    }
}
