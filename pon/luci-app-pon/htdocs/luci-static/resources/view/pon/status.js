// SPDX-License-Identifier: Apache-2.0

'use strict';
'require dom';
'require fs';
'require poll';
'require uci';
'require view';

function isEponMode(mode) {
	return (mode || '').indexOf('epon-') === 0;
}

function modeLabel(mode) {
	switch (mode) {
	case 'gpon': return _('GPON');
	case 'xgpon': return _('XG-PON');
	case 'xgspon': return _('XGS-PON');
	case 'epon-1g': return _('EPON 1G/1G');
	case 'epon-10g-1g': return _('10G-EPON 10G/1G');
	case 'epon-10g-10g': return _('10G-EPON 10G/10G');
	case 'none': return _('Not active');
	default: return mode || _('Not active');
	}
}

function getLineModes(item) {
	var line = item.line || {};
	var configured = line.configured_mode || item.section.mode || '';
	var active = line.active_mode;

	if (active === 'none')
		active = '';

	return {
		configured: configured,
		active: active,
		shown: active || configured,
		pending: line.mode_pending === true
	};
}

function displayBoolean(value) {
	if (value === true || value === 1 || value === '1')
		return _('Yes', 'PON status boolean');
	if (value === false || value === 0 || value === '0')
		return _('No', 'PON status boolean');
	return _('Unknown');
}

function displayFrontendMetric(frontend, field, unit) {
	if (frontend.error)
		return _('Read failed');
	if (!Object.prototype.hasOwnProperty.call(frontend, field))
		return _('Not supported');
	return Number(frontend[field]).toFixed(2) + ' ' + unit;
}

function displayLifecycle(value) {
	switch (value) {
	case 'stopped': return _('Stopped');
	case 'wait-optical-signal': return _('Waiting for optical signal');
	case 'pma-configured': return _('PMA configured');
	case 'wait-line-sync': return _('Waiting for line synchronization');
	case 'protocol-activating': return _('Protocol activation in progress');
	case 'operational': return _('Operational');
	case 'error': return _('Error');
	default: return value || _('Unknown');
	}
}

function displayMpcpState(value) {
	switch (value) {
	case 'wait': return _('Waiting for discovery');
	case 'registering': return _('Waiting for Discovery Gate');
	case 'register-request': return _('Register Request sent');
	case 'register-pending': return _('Register received; ACK pending');
	case 'registered': return _('Registered');
	case 'denied': return _('Registration denied');
	default: return value || _('Unknown');
	}
}

function displayOnuState(value) {
	switch (value) {
	case 'O1': return _('O1 — Initial');
	case 'O2': return _('O2 — Standby');
	case 'O3': return _('O3 — Serial number');
	case 'O2_3': return _('O2-3 — Serial number');
	case 'O4': return _('O4 — Ranging');
	case 'O5': return _('O5 — Operation');
	case 'O6': return _('O6 — Popup');
	case 'O7': return _('O7 — Emergency stop');
	default: return value || _('Unknown');
	}
}

function displaySync(value) {
	if (value === 'not-applicable') return _('Not applicable');
	switch (value) {
	case 'hunt': return _('Hunt');
	case 'pre-sync': return _('Pre-sync');
	case 'in-sync': return _('Synchronized');
	case 're-sync': return _('Re-synchronizing');
	default: return value || _('Unknown');
	}
}

function displayAuthentication(value, loidConfigured, serviceReady) {
	if (value === 'not-reported' && loidConfigured === false)
		return _('LOID is not configured');
	if (value === 'not-reported' && loidConfigured && serviceReady)
		return _('Service ready (LOID result unconfirmed)');

	switch (value) {
	case 'not-requested': return _('OLT did not request authentication');
	case 'pending': return _('Pending');
	case 'not-reported': return _('No LOID authentication result received from OLT');
	case 'not-authenticated': return _('Not authenticated');
	case 'accepted': return _('Accepted');
	case 'loid-not-found': return _('LOID does not exist');
	case 'password-mismatch': return _('LOID exists, but the password is incorrect');
	case 'loid-conflict': return _('LOID is already authenticated by another ONU');
	case 'reserved-status': return _('Reserved authentication status');
	default: return value || _('Unknown');
	}
}

function displayBackendState(value) {
	switch (value) {
	case 'inactive': return _('Data path inactive');
	case 'waiting-for-gem': return _('Waiting for GEM configuration');
	case 'waiting-for-alloc-id': return _('Waiting for PLOAM Alloc-ID assignment');
	case 'alloc-id-timeout': return _('PLOAM did not assign the Alloc-IDs in time');
	case 'kernel-mapping-present': return _('Existing kernel mapping');
	case 'applied': return _('Applied');
	case 'multiple-gems-unsupported': return _('Multiple data paths require packet classification');
	case 'apply-failed': return _('Failed to apply mapping');
	case 'clear-failed': return _('Failed to clear mapping');
	default: return value || _('Unknown');
	}
}

function displayCtcDiscovery(value) {
	switch (value) {
	case 'passive-wait': return _('Waiting for CTC discovery');
	case 'version-offered': return _('CTC version offered');
	case 'operational': return _('Operational');
	default: return value || _('Unknown');
	}
}

function displayVlanMode(value) {
	switch (value) {
	case 0: return _('Transparent');
	case 1: return _('Tag');
	case 2: return _('Translation');
	case 3: return _('N:1 aggregation');
	case 4: return _('Trunk');
	default: return _('Not provisioned');
	}
}

function displayVlanIds(values) {
	return Array.isArray(values.vlan_ids) && values.vlan_ids.length > 0
		? values.vlan_ids.join(', ') : _('Not provisioned');
}

function transparentUnicast(values) {
	// A kernel wildcard can also be the fallback for an unresolved filter.
	return values.data_path_all_vlans === true && (!Array.isArray(values.service_paths) ||
		values.service_paths.some(function(path) {
			return validServicePath(path) && !path.multicast && path.vlan_id === 65535 &&
				(path.pbit_mask === 0 || path.pbit_mask === 255);
		}));
}

function displayOmciVlanIds(values) {
	if (Array.isArray(values.vlan_ids) && values.vlan_ids.length > 0)
		return values.vlan_ids.join(', ');
	if (transparentUnicast(values))
		return _('Any VLAN (transparent)');
	return _('Not provisioned');
}

function isVlanId(id) {
	return Number.isInteger(id) && id >= 1 && id <= 4094;
}

function displayOltVlanIds(values) {
	// Older pond versions only expose the three per-role lists.
	var ids = Array.isArray(values.olt_vlan_ids) ? values.olt_vlan_ids :
		[ values.vlan_ids, values.multicast_vlan_ids, values.igmp_upstream_vlan_ids ]
			.filter(Array.isArray).flat();
	var vids = Array.from(new Set(ids.filter(isVlanId))).sort(function(a, b) { return a - b; });

	if (vids.length)
		return vids.join(', ');
	return transparentUnicast(values) ? _('Any VLAN (transparent)') : _('Not provisioned');
}

function displayMulticastVlanIds(values) {
	return Array.isArray(values.multicast_vlan_ids) && values.multicast_vlan_ids.length > 0
		? values.multicast_vlan_ids.join(', ') : _('Not provisioned');
}

function displayIgmpUpstreamVlanIds(values) {
	if (Array.isArray(values.igmp_upstream_vlan_ids) && values.igmp_upstream_vlan_ids.length > 0)
		return values.igmp_upstream_vlan_ids.join(', ');
	if (Array.isArray(values.igmp_upstream_tag_controls) &&
	    values.igmp_upstream_tag_controls.indexOf(0) >= 0)
		return _('Unchanged');
	return _('Not provisioned');
}

function displayIgmpTagControl(values) {
	var labels = {
		0: _('Transparent'),
		1: _('Add tag'),
		2: _('Replace TCI'),
		3: _('Replace VID')
	};

	return Array.isArray(values.igmp_upstream_tag_controls) &&
		values.igmp_upstream_tag_controls.length > 0
		? values.igmp_upstream_tag_controls.map(function(value) {
			return labels[value] || String(value);
		}).join(', ')
		: _('Not provisioned');
}

function displayBroadcastKeys(values) {
	if (!values.enhanced_security)
		return _('Enhanced security disabled');
	return Array.isArray(values.broadcast_key_indexes) && values.broadcast_key_indexes.length > 0
		? _('Key index %s').format(values.broadcast_key_indexes.join(', ')) : _('Not provisioned');
}

function loadProtocolStatus(section, unavailable, invalid) {
	return L.resolveDefault(
		fs.exec('/usr/bin/pondctl', [ 'status', '--line', section.line ]), null
	).then(function(result) {
		if (result == null || result.code !== 0)
			return { section: section, values: {}, error: unavailable +
				(result && result.stderr ? ': ' + result.stderr.trim() : '') };
		try {
			var values = JSON.parse(result.stdout);
			if (!values || typeof values !== 'object' || Array.isArray(values))
				throw new Error('status schema');
			return { section: section, values: values, error: null };
		} catch (exception) {
			return { section: section, values: {}, error: invalid };
		}
	});
}

function loadStatus() {
	var lines = uci.sections('pon', 'xpon'),
		lineByName = {};

	lines.forEach(function(section) {
		lineByName[section['.name']] = section;
	});

	var lineJobs = lines.map(function(section) {
		var device = section.device || '';

		if (!device)
			return Promise.resolve({ section: section, line: {}, error: _('No device configured') });
		return L.resolveDefault(fs.exec('/usr/sbin/ponctl',
			[ '--device', device, 'status', '--json' ]), null).then(function(result) {
			if (result == null || result.code !== 0)
				return { section: section, line: {}, error: _('Device unavailable') +
					(result && result.stderr ? ': ' + result.stderr.trim() : '') };
			var snapshot;
			try {
				snapshot = JSON.parse(result.stdout);
				if (snapshot.schema_version !== 1 || !snapshot.line)
					throw new Error('status schema');
			} catch (error) {
				return { section: section, line: {},
					error: _('Invalid status response') };
			}
			return {
				section: section,
				line: snapshot.line,
				frontend: snapshot.frontend,
				registration: snapshot.registration,
				datapath: snapshot.datapath,
				counters: snapshot.counters
			};
		});
	});

	return Promise.all([
		Promise.all(lineJobs),
			Promise.all(uci.sections('pon', 'omci').filter(function(section) {
				var line = lineByName[section.line], mode = line ? line.mode || '' : '';
				return mode.indexOf('epon-') !== 0;
			}).map(function(section) {
				return loadProtocolStatus(section,
					_('Unable to read OMCI status'), _('Invalid OMCI status response'));
			})),
			Promise.all(uci.sections('pon', 'oam').filter(function(section) {
				var line = lineByName[section.line], mode = line ? line.mode || '' : '';
				return mode.indexOf('epon-') === 0;
			}).map(function(section) {
				return loadProtocolStatus(section,
					_('Unable to read OAM status'), _('Invalid OAM status response'));
		}))
	]).then(function(results) {
		return { lines: results[0], omci: results[1], oam: results[2] };
	});
}

function row(label, value, wrap) {
	var style = wrap ? 'white-space: normal; overflow-wrap: anywhere' : '';

	return E('tr', { 'class': 'tr' }, [
		E('td', { 'class': 'td left', 'style': 'width: 42%; ' + style }, label),
		E('td', { 'class': 'td left', 'style': style },
			value == null || value === '' ? _('Unknown') : String(value))
	]);
}

function statusTable(title, rows) {
	return E('div', { 'class': 'cbi-section' }, [
		E('h3', {}, title), E('table', { 'class': 'table' }, rows)
	]);
}

function detailsTable(title, rows, instance) {
	return E('details', {
		'class': 'cbi-section',
		'data-pon-details': instance
	}, [
		E('summary', {}, E('strong', {}, title)),
		E('table', { 'class': 'table' }, rows)
	]);
}

function modeRows(mode) {
	return [
		row(_('Current line mode'), modeLabel(mode.active)),
		row(_('Configured line mode'), modeLabel(mode.configured)),
		row(_('Configuration state'), !mode.active ? _('Line stopped') :
			(mode.pending ? _('Takes effect after interface restart') : _('Applied')))
	];
}

function validServicePath(path) {
	return path && typeof path.multicast === 'boolean' &&
		Number.isInteger(path.gem_id) && path.gem_id >= 0 && path.gem_id <= 65535 &&
		Number.isInteger(path.alloc_id) && path.alloc_id >= 0 && path.alloc_id <= 65535 &&
		Number.isInteger(path.pbit_mask) && path.pbit_mask >= 0 && path.pbit_mask <= 255 &&
		(path.vlan_id === 65535 || isVlanId(path.vlan_id));
}

function servicePathRows(paths) {
	return paths.filter(validServicePath).map(function(path) {
		var kind = path.multicast ? _('Multicast') : _('Unicast');
		var vlan = path.vlan_id === 65535 ? _('Any VLAN') : 'VLAN ' + path.vlan_id;
		var fields = [];

		if (!path.multicast && path.alloc_id !== 65535)
			fields.push('Alloc-ID ' + path.alloc_id);
		fields.push('GEM-ID ' + path.gem_id);
		if (path.pbit_mask)
			fields.push(_('P-bit mask %s').format('0x' + ('0' + path.pbit_mask.toString(16)).slice(-2)));
		return row(kind + ' · ' + vlan, fields.join(' · '), true);
	});
}

function renderLine(item, omci) {
	var line = item.line || {};
	var frontend = item.frontend || {};
	var registration = item.registration || {};
	var counters = item.counters || {};
	var datapath = item.datapath || {};
	var mode = getLineModes(item);
	var title = _('PON line: %s (%s)').format(item.section['.name'], item.section.device || '-');
	var main = modeRows(mode);
	var paths = [];
	var details;

	if (item.error)
		return { mode: mode.shown, nodes: [ statusTable(title, [ row(_('Error'), item.error) ]) ] };
	main.push(
		row(_('Line state'), displayLifecycle(line.lifecycle)),
		row(_('Optical signal detected'), displayBoolean(line.optical_signal)),
		row(_('Receive optical power'), displayFrontendMetric(
			frontend, 'rx_power_dbm', 'dBm')),
		row(_('Transmit optical power'), displayFrontendMetric(
			frontend, 'tx_power_dbm', 'dBm')),
		row(_('Optical frontend temperature'), displayFrontendMetric(
			frontend, 'temperature_celsius', '°C'))
	);
	if (isEponMode(mode.shown)) {
		main.push(
			row(_('PCS synchronized'), displayBoolean(line.pcs_sync)),
			row(_('MPCP state'), displayMpcpState(registration.mpcp_state)),
			row(_('LLID0'), registration.llid_valid === true ? registration.llid : _('Not assigned')),
			row(_('LLID0 data path configured'), displayBoolean(datapath.data_path_configured)),
			row(_('Upstream burst transmitter ready'), displayBoolean(registration.upstream_tx_armed))
		);
		details = [
			row(_('Last start error'), line.last_start_error),
			row(_('PCS profile'), line.pcs_profile_valid ? line.pcs_profile : _('Not configured')),
			row(_('Receiver activation count'), counters.rx_start_count),
			row(_('PCS synchronization losses'), counters.sync_losses),
			row(_('PCS recovery attempts'), counters.recoveries),
			row(_('Full PMA reinitializations'), counters.full_reinitializations),
			row(_('Discovery Gates received'), counters.discovery_gates),
			row(_('Register Request commands submitted'), counters.register_requests),
			row(_('Register messages received'), counters.register_messages),
			row(_('Register ACKs transmitted'), counters.register_acks),
			row(_('Register NACKs'), counters.register_nacks),
			row(_('MPCP timeouts'), counters.mpcp_timeouts),
			row(_('MAC error conditions'), counters.mac_errors)
		];
	} else {
		main.push(
			row(_('PHY ready'), displayBoolean(line.phy_ready)),
			row(mode.shown === 'gpon' ? _('GTC state') : _('XGTC state'),
				displaySync(line.xgtc_sync)),
			row(_('ONU state'), displayOnuState(registration.onu_state)),
			row(_('ONU-ID'), registration.onu_id_valid === true ? registration.onu_id : _('Not assigned'))
		);
		if (registration.onu_state === 'O5' && omci && omci.channel_available === true) {
			main.push(row(_('OLT-provisioned VLAN IDs'), displayOltVlanIds(omci), true));
			if (Array.isArray(omci.service_paths))
				paths = servicePathRows(omci.service_paths);
		}
		main.push(
			row(_('Kernel data path configured'), displayBoolean(datapath.data_path_configured)),
			row(_('Service ready'), displayBoolean(datapath.service_ready)),
			row(_('Upstream burst transmitter ready'), displayBoolean(registration.upstream_tx_armed))
		);
		details = [
			row(_('Last start error'), line.last_start_error),
			row(_('Receiver activation count'), counters.rx_start_count),
			row(_('Line synchronization losses'), counters.sync_losses),
			row(_('Receiver recovery attempts'), counters.recoveries),
			row(_('Full PMA reinitializations'), counters.full_reinitializations),
			row(_('Downstream transport frames'), counters.xgtc_rx),
			row(_('Downstream PLOAMd received'), counters.ploamd_rx),
			row(_('Downstream GEM frames'), counters.xgem_rx),
			row(_('Upstream bursts transmitted'), counters.upstream_bursts_tx),
			row(_('Upstream PLOAMu transmitted'), counters.ploamu_tx),
			row(_('Upstream GEM frames'), counters.xgem_tx)
		];
	}
	details.push(
		row(_('Calibration state'), ({
			ready: _('Loaded'), missing: _('Missing'), invalid: _('Invalid format'),
			'not-required': _('Not required'), unknown: _('Unknown')
		})[frontend.calibration] || _('Unknown')),
		row(_('Frontend TX gate enabled'), frontend.error ?
			_('Read failed') : displayBoolean(frontend.tx_gate_enabled))
	);

	return { mode: mode.shown, nodes: [
		statusTable(title, main),
		...(paths.length ? [ detailsTable(_('OLT-provisioned GEM / VLAN mappings'),
			paths, 'omci-' + item.section['.name']) ] : []),
		detailsTable(isEponMode(mode.shown) ? _('EPON line counters and diagnostics') :
			_('ITU-T PON counters and diagnostics'), details, item.section['.name'])
	] };
}

function renderOmci(item, line) {
	var values = item.values;
	var title = _('OMCI: %s (%s)').format(item.section['.name'], item.section.device || '-');

	if (item.error)
		return statusTable(title, [ row(_('Error'), item.error) ]);
	// An older agent can retain the previous registration after carrier loss.
	var online = line && !line.error && line.registration &&
		line.registration.onu_state === 'O5' && values.channel_available === true;
	var current = online ? values : {};
	var serviceReady = online && line.datapath && line.datapath.service_ready === true;

	return statusTable(title, [
		row(_('OMCI channel online'), displayBoolean(values.channel_available)),
		row(_('LOID configured locally'), displayBoolean(values.loid_configured)),
		row(_('LOID authentication'), displayAuthentication(current.authentication_meaning,
			values.loid_configured, serviceReady), true),
		row(_('OLT vendor ID'), current.olt_vendor_id),
		row(_('OLT equipment ID'), current.olt_equipment_id),
		row(_('OLT version'), current.olt_version),
		row(_('Data path state'), displayBackendState(online ? values.backend_state : 'inactive')),
		row(_('Active Alloc-ID'), current.active_alloc_id),
		row(_('Active GEM-ID'), current.active_gem_id),
		row(_('OMCI VLAN IDs'), displayOmciVlanIds(current), true),
		row(_('Multicast downstream VLAN IDs'), displayMulticastVlanIds(current), true),
		row(_('IGMP upstream tag action'), displayIgmpTagControl(current)),
		row(_('IGMP upstream VLAN IDs'), displayIgmpUpstreamVlanIds(current), true),
		row(_('OLT broadcast keys'), online ? displayBroadcastKeys(values) : null),
		row(_('Received OMCI messages'), values.rx_messages),
		row(_('OMCI parse errors'), values.parse_errors),
		...(values.parse_errors > 0 ? [
			row(_('Last OMCI parse error'), values.last_parse_error || _('Error details unavailable'), true)
		] : [])
	]);
}

function renderOam(item) {
	var values = item.values;
	var title = _('EPON OAM: %s (%s)').format(item.section['.name'], item.section.device || '-');
	var rows;

	if (item.error)
		return statusTable(title, [ row(_('Error'), item.error) ]);
	rows = [
		row(_('LLID OAM channel online'), displayBoolean(values.channel_available)),
		row(_('IEEE OAM discovery completed'),
			displayBoolean(values.ieee_discovery_completed)),
		row(_('Configured OAM profile'), values.operator === 'ctc' ?
			_('IEEE 802.3ah + CTC') : _('IEEE 802.3ah'))
	];
	if (values.operator === 'ctc') {
		rows.push(
			row(_('CTC discovery'), displayCtcDiscovery(values.ctc_discovery_state)),
			row(_('CTC version'), values.ctc_version == null ?
				_('Not negotiated') : '0x' + Number(values.ctc_version).toString(16)),
			row(_('LOID configured locally'), displayBoolean(values.loid_configured)),
			row(_('LOID authentication'), displayAuthentication(values.authentication_status)),
			row(_('CTC VLAN mode'), displayVlanMode(values.vlan_mode)),
			row(_('CTC VLAN IDs'), displayVlanIds(values))
		);
	}
	rows.push(
		row(_('Received OAM messages'), values.rx_messages),
		row(_('OAM parse errors'), values.parse_errors)
	);
	return statusTable(title, rows);
}

function renderStatus(data) {
	var nodes = [];
	var activeModes = {};
	var omciByLine = Object.create(null);
	var linesByName = Object.create(null);

	data.omci.forEach(function(item) {
		if (!item.error)
			omciByLine[item.section.line] = item.values;
	});
	data.lines.forEach(function(item) {
		var name = item.section['.name'];
		var rendered = renderLine(item, omciByLine[name]);

		activeModes[name] = rendered.mode;
		linesByName[name] = item;
		rendered.nodes.forEach(function(node) { nodes.push(node); });
	});
	data.omci.forEach(function(item) {
		if (!isEponMode(activeModes[item.section.line || '']))
			nodes.push(renderOmci(item, linesByName[item.section.line]));
	});
	data.oam.forEach(function(item) {
		if (isEponMode(activeModes[item.section.line || '']))
			nodes.push(renderOam(item));
	});

	if (nodes.length === 0)
		nodes.push(E('p', {}, _('No PON instances are configured.')));
	return nodes;
}

return view.extend({
	load: function() {
		return uci.load('pon').then(loadStatus);
	},

	render: function(data) {
		var container = E('div', { 'id': 'pon-status' }, renderStatus(data));
		var root = E('div', { 'class': 'cbi-map' }, [
			E('h2', {}, _('PON status')), container
		]);

		poll.add(function() {
			return loadStatus().then(function(status) {
				var opened = Object.create(null);

				/* Polling rebuilds the tables, so keep expanded counters open. */
				container.querySelectorAll('details[data-pon-details]').forEach(function(node) {
					if (node.open)
						opened[node.getAttribute('data-pon-details')] = true;
				});
				dom.content(container, renderStatus(status));
				container.querySelectorAll('details[data-pon-details]').forEach(function(node) {
					node.open = opened[node.getAttribute('data-pon-details')] === true;
				});
			});
		}, 3);
		return root;
	},

	handleSaveApply: null,
	handleSave: null,
	handleReset: null
});
