// SPDX-License-Identifier: Apache-2.0
'use strict';
'require fs';
'require network';
'require rpc';
'require uci';
'require ui';
'require view';

const pendingChanges = rpc.declare({ object: 'uci', method: 'changes', expect: { changes: {} } });
const networkConfig = 'network';
const iptvSection = 'pons_iptv';
const bridgeName = 'br-pons-iptv';
const deviceNames = {
	pons_iptv_up: 'pons-iptv-up',
	pons_iptv_mc: 'pons-iptv-mc',
	pons_iptv_lan: 'pons-iptv-lan',
	pons_iptv_br: bridgeName
};
const modeNames = {
	'': _('Automatic (board default)'),
	gpon: 'GPON',
	xgpon: 'XG-PON',
	xgspon: 'XGS-PON',
	'epon-10g-1g': '10G-EPON 10G/1G',
	'epon-10g-10g': '10G-EPON 10G/10G'
};

function setOptions(config, section, options) {
	for (const [name, value] of Object.entries(options)) {
		if (JSON.stringify(uci.get(config, section, name) ?? '') === JSON.stringify(value))
			continue;
		if (value === '')
			uci.unset(config, section, name);
		else
			uci.set(config, section, name, value);
	}
}

function ensureSection(name, type, options) {
	if (!uci.get(networkConfig, name))
		uci.add(networkConfig, type, name);
	setOptions(networkConfig, name, options);
}

function vlanDevice(section, parent, vlan) {
	ensureSection(section, 'device', {
		name: deviceNames[section], type: '8021q', ifname: parent, vid: vlan
	});
}

function writeIptv(bridge, old, values, uplink) {
	const { iptv, port, upstream, multicast, localTag } = values;
	if (iptv === 'keep')
		return;

	if (bridge) {
		const ports = new Set(L.toArray(bridge.ports));
		if (old?.mode === 'dedicated')
			ports.add(old.port);
		if (iptv === 'dedicated')
			ports.delete(port);
		setOptions(networkConfig, bridge['.name'], { ports: Array.from(ports) });
	}

	const needed = [];
	if (iptv !== 'off') {
		vlanDevice('pons_iptv_up', uplink, upstream);
		needed.push('pons_iptv_up');
		if (multicast && multicast !== upstream) {
			vlanDevice('pons_iptv_mc', uplink, multicast);
			needed.push('pons_iptv_mc');
		}
		const ports = needed.map(name => deviceNames[name]);
		if (iptv === 'shared') {
			vlanDevice('pons_iptv_lan', port, localTag);
			needed.push('pons_iptv_lan');
			ports.push(deviceNames.pons_iptv_lan);
		} else {
			ports.push(port);
		}
		ensureSection('pons_iptv_br', 'device', {
			name: bridgeName, type: 'bridge', ports, igmp_snooping: '0'
		});
		needed.push('pons_iptv_br');
		ensureSection(iptvSection, 'interface', {
			proto: 'none', device: bridgeName, delegate: '0',
			pon_setup_mode: iptv, pon_setup_port: port
		});
	} else {
		uci.remove(networkConfig, iptvSection);
	}
	for (const name of Object.keys(deviceNames))
		if (!needed.includes(name))
			uci.remove(networkConfig, name);
}

function modeFor(line, value) {
	return value || line.defaultMode;
}

function authSection(line, mode) {
	return modeFor(line, mode).startsWith('epon-') ? line.oam : line.omci;
}

function validVlan(value) {
	return /^\d{1,4}$/.test(value) && Number(value) >= 1 && Number(value) <= 4094;
}

return view.extend({
	handleSave: null,
	handleSaveApply: null,
	handleReset: null,

	async load() {
		const [, devices] = await Promise.all([
			uci.load([ 'pon', networkConfig ]),
			network.getDevices(),
			L.resolveDefault(uci.load('iptv'))
		]);
		const controls = uci.sections('pon');
		const lines = await Promise.all(uci.sections('pon', 'xpon').filter(s => s.device).map(async section => {
			const name = section['.name'];
			const find = type => controls.find(s => s['.type'] === type && s.line === name);
			const result = await L.resolveDefault(fs.exec('/usr/libexec/pon-setup-modes', [section.device]));
			if (result?.code !== 0)
				return null;
			const [defaultMode, gpon] = result.stdout.trim().split('\n');
			return { section, omci: find('omci'), oam: find('oam'), defaultMode, gpon: !!gpon };
		}));
		return [lines.filter(Boolean), devices];
	},

	render([lines, devices]) {
		const heading = E('h2', {}, _('PON Setup Wizard'));
		if (!lines.length)
			return E('div', {}, [heading, E('p', {}, _('No supported PON line was found.'))]);
		if (!L.hasViewPermission())
			return E('div', {}, [heading, E('p', {}, _('Write access is required to use this wizard.'))]);

		const wan = uci.get(networkConfig, 'wan') || {};
		const lan = uci.get(networkConfig, 'lan', 'device') || '';
		const sections = uci.sections(networkConfig, 'device');
		const bridge = sections.find(s => s.name === lan && s.type === 'bridge');
		const lanPorts = L.toArray(bridge?.ports ?? lan);
		const oldInterface = uci.get(networkConfig, iptvSection);
		const old = oldInterface?.device === bridgeName ? {
			mode: oldInterface.pon_setup_mode, port: oldInterface.pon_setup_port
		} : null;
		const safeBridge = bridge && bridge.vlan_filtering !== '1' &&
			!uci.sections(networkConfig, 'bridge-vlan').some(s => s.device === bridge.name);
		const occupied = (port, vid) => sections.some(s =>
			!Object.keys(deviceNames).includes(s['.name']) &&
			(s.name === port + '.' + vid || (s.ifname === port && s.vid === vid))) ||
			uci.sections(networkConfig, 'interface').some(s => s['.name'] !== iptvSection &&
				(s.device === port + '.' + vid || L.toArray(s.ifname).includes(port + '.' + vid)));
		const ports = [...new Set([...lanPorts, old?.port].filter(Boolean))].filter(port =>
			!lines.some(line => line.section.device === port) &&
			devices.some(d => d.getName() === port && ['ethernet', 'switch'].includes(d.getType())));
		const legacy = uci.get('iptv', 'config', 'enabled') === '1' ||
			!!uci.get(networkConfig, 'luci_iptv');
		const reserved = (oldInterface && !old) ||
			Object.entries(deviceNames).some(([name, device]) =>
				sections.some(s => s['.name'] === name && (!old || s.name !== device) ||
					s.name === device && s['.name'] !== name));
		const lineIndex = lines.findIndex(({section}) =>
			wan.device === section.device || wan.device?.startsWith(section.device + '.'));

		const panel = E('div', { 'class': 'cbi-section' });
		const feedback = E('p', { 'role': 'alert', 'class': 'alert-message error', 'hidden': true });
		const titles = [_('PON registration'), _('Internet'), _('IPTV'), _('Review')];
		const inputs = {};
		let step = 0;

		function select(name, id, choices, value, help) {
			const input = E('select', { id, 'class': 'cbi-input-select' },
				choices.map(([key, label]) => E('option', { value: key }, label)));
			input.value = value ?? '';
			return row(name, id, input, help);
		}

		function input(name, id, value, options = {}) {
			return row(name, id, E('input', {
				id, type: options.password ? 'password' : 'text',
				'class': 'cbi-input-text', value: value ?? '', autocomplete: 'off',
				inputmode: options.numeric ? 'numeric' : 'text'
			}), options.help);
		}

		function row(name, id, element, help) {
			inputs[id] = element;
			return E('div', { 'class': 'cbi-value' }, [
				E('label', { 'class': 'cbi-value-title', 'for': id }, name),
				E('div', { 'class': 'cbi-value-field' }, [
					element, help ? E('div', { 'class': 'cbi-value-description' }, help) : ''
				])
			]);
		}

		function wanVlan(line) {
			return wan.device?.startsWith(line.section.device + '.') ?
				wan.device.substring(line.section.device.length + 1) : '';
		}

		const values = {
			line: String(Math.max(lineIndex, 0)),
			proto: lineIndex >= 0 && wan.proto === 'dhcp' ? 'dhcp' : 'pppoe',
			vlan: wanVlan(lines[Math.max(lineIndex, 0)]),
			username: wan.username || '', password: wan.password || '',
			iptv: legacy || reserved ? 'keep' : old?.mode || 'off',
			port: old?.port || '',
			upstream: uci.get(networkConfig, 'pons_iptv_up', 'vid') || '',
			multicast: uci.get(networkConfig, 'pons_iptv_mc', 'vid') || '',
			localTag: uci.get(networkConfig, 'pons_iptv_lan', 'vid') || ''
		};

		const line = () => lines[Number(values.line)];
		function loadAuth() {
			const auth = authSection(line(), values.mode);
			values.loid = auth?.loid || '';
			values.loid_password = auth?.loid_password || '';
			values.vendor_id = auth?.vendor_id || '';
			values.vendor_choice = null;
			values.vendor_custom = '';
		}
		function loadLine() {
			const config = line().section;
			values.mode = config.mode || '';
			values.serial_number = config.serial_number || '';
			values.registration_id = config.registration_id || '';
			loadAuth();
		}
		loadLine();

		function read() {
			for (const [id, element] of Object.entries(inputs))
				values[id] = element.value;
			if (inputs.vendor_choice)
				values.vendor_id = values.vendor_choice === 'custom' ? values.vendor_custom : values.vendor_choice;
		}

		function vendorFields() {
			const choices = [
				['', _('Default')],
				['ZTEG', 'ZTEG · ' + _('ZTE')],
				['HWTC', 'HWTC · ' + _('Huawei')],
				['FHTT', 'FHTT · ' + _('FiberHome')],
				['ALCL', 'ALCL · ' + _('Nokia / Alcatel-Lucent')]
			];
			if (values.vendor_choice === null) {
				const preset = choices.some(([code]) => code === values.vendor_id);
				values.vendor_choice = preset ? values.vendor_id : 'custom';
				values.vendor_custom = preset ? '' : values.vendor_id;
			}
			choices.push(['custom', _('Custom')]);
			const selector = select(_('Vendor ID'), 'vendor_choice', choices, values.vendor_choice);
			const custom = input(_('Custom Vendor ID'), 'vendor_custom', values.vendor_custom,
				{ help: _('Vendor ID must contain exactly four printable ASCII characters.') });
			custom.style.display = values.vendor_choice === 'custom' ? '' : 'none';
			inputs.vendor_choice.addEventListener('change', () => {
				const selected = inputs.vendor_choice.value === 'custom';
				custom.style.display = selected ? '' : 'none';
				if (selected)
					inputs.vendor_custom.focus();
			});
			return [selector, custom];
		}

		function registration() {
			const result = [];
			if (lines.length > 1) {
				result.push(select(_('PON interface'), 'line', lines.map(({section}, i) =>
					[String(i), section.device]), values.line));
				inputs.line.addEventListener('change', () => {
					read();
					values.vlan = wanVlan(line());
					loadLine();
					draw();
				});
			}
			result.push(select(_('PON mode'), 'mode', Object.entries(modeNames)
				.filter(([mode]) => mode !== 'gpon' || line().gpon || values.mode === 'gpon')
				.concat(values.mode === 'epon-1g' ? [['epon-1g', 'EPON 1G']] : []), values.mode,
				[
					_('Automatic uses this board’s driver default (%s).').format(modeNames[line().defaultMode] || line().defaultMode),
					' ',
					E('span', {}, _('GPON availability depends on the optical frontend design.'))
				]));
			inputs.mode.addEventListener('change', () => {
				const previous = authSection(line(), values.mode);
				read();
				if (previous !== authSection(line(), values.mode))
					loadAuth();
				draw();
			});
			if (authSection(line(), values.mode)) {
				result.push(input('LOID', 'loid', values.loid));
				result.push(input(_('LOID password'), 'loid_password', values.loid_password,
					{ password: true, help: _('Optional.') }));
			}
			const isEpon = modeFor(line(), values.mode).startsWith('epon-');
			const optional = [];
			if (!isEpon) {
				optional.push(input(_('Serial number (SN)'), 'serial_number', values.serial_number,
					{ help: _('Use 16 hexadecimal digits or a four-character vendor prefix and eight hexadecimal digits.') }));
				optional.push(input(_('Registration ID / PLOAM password'), 'registration_id', values.registration_id,
					{ password: true, help: _('Leave blank to use the board default.') }));
			}
			if (authSection(line(), values.mode))
				optional.push(...vendorFields());
			result.push(E('details', { 'class': 'cbi-section', open: values._advanced ? '' : null }, [
				E('summary', {}, _('Optional registration settings')), ...optional
			]));
			result[result.length - 1].addEventListener('toggle', ev => { values._advanced = ev.target.open; });
			return result;
		}

		function internet() {
			const rows = [
				select(_('Connection type'), 'proto', [['pppoe', 'PPPoE'], ['dhcp', _('IPoE (DHCP)')]], values.proto),
				input(_('Internet VLAN'), 'vlan', values.vlan,
					{ numeric: true, help: _('Leave blank for an untagged connection.') })
			];
			inputs.proto.addEventListener('change', () => { read(); draw(); });
			if (values.proto === 'pppoe')
				rows.push(input(_('PPPoE username'), 'username', values.username),
					input(_('PPPoE password'), 'password', values.password, { password: true }));
			return rows;
		}

		function iptv() {
			if (legacy || reserved)
				return [E('p', {}, _('The existing IPTV configuration will be kept.'))];

			const choices = [['off', _('Disabled')]];
			if (safeBridge && ports.length > 1)
				choices.push(['dedicated', _('Dedicated IPTV port')]);
			if (ports.length && (!bridge || safeBridge))
				choices.push(['shared', _('Internet and IPTV on one cable')]);
			if (old && !choices.some(([value]) => value === old.mode))
				choices.push(['keep', _('Keep current IPTV configuration')]);
			const rows = [select(_('IPTV mode'), 'iptv', choices, values.iptv)];
			inputs.iptv.addEventListener('change', () => { read(); draw(); });
			if (values.iptv === 'off' || values.iptv === 'keep')
				return rows;

			rows.push(select(_('LAN port'), 'port', [['', _('Select a port')], ...ports.map(port => [port, port])],
				values.port, values.iptv === 'dedicated' ?
					_('Connect the set-top box directly. This port will be removed from the LAN.') :
					_('The selected port carries ordinary LAN traffic and a tagged IPTV VLAN. Use a VLAN-aware switch at the other end.')));
			rows.push(input(_('IPTV upstream VLAN'), 'upstream', values.upstream,
				{ numeric: true, help: _('Carries set-top box signaling, including IGMP joins.') }));
			rows.push(input(_('IPTV multicast VLAN'), 'multicast', values.multicast,
				{ numeric: true, help: _('Leave blank if multicast uses the upstream VLAN.') }));
			if (values.iptv === 'shared')
				rows.push(input(_('IPTV VLAN on the LAN cable'), 'localTag', values.localTag,
					{ numeric: true, help: _('Leave blank to reuse the IPTV upstream VLAN ID.') }));
			return rows;
		}

		function review() {
			const wanDevice = line().section.device + (values.vlan ? '.' + Number(values.vlan) : '');
			const summary = [
				[_('PON mode'), modeNames[values.mode] || values.mode],
				[_('Internet'), (values.proto === 'pppoe' ? 'PPPoE' : _('IPoE (DHCP)')) + ' · ' + wanDevice]
			];
			if (values.iptv === 'off' || values.iptv === 'keep') {
				summary.push([_('IPTV'), values.iptv === 'off' ? _('Disabled') : _('Keep current IPTV configuration')]);
			} else {
				summary.push([_('IPTV'), values.port + ' · ' + (values.iptv === 'shared' ?
					_('Internet and IPTV on one cable') : _('Dedicated IPTV port'))]);
				summary.push([_('IPTV upstream VLAN'), values.upstream]);
				summary.push([_('IPTV multicast VLAN'), values.multicast || values.upstream]);
				if (values.iptv === 'shared')
					summary.push([_('IPTV VLAN on the LAN cable'), values.localTag || values.upstream]);
			}
			return [E('div', { style: 'padding-inline-start: 1rem;' }, [
				E('dl', { style: 'margin-block: 0.75rem;' }, summary.map(([name, value]) =>
					E('div', { style: 'margin-block-end: 0.75rem;' }, [
						E('dt', {}, name),
						E('dd', { style: 'margin-block-start: 0.25rem;' }, value)
					]))),
				E('p', {}, _('Applying these settings may briefly interrupt the Internet connection.'))
			])];
		}

		function validate() {
			if (step === 0) {
				const auth = authSection(line(), values.mode);
				if (!auth)
					return _('The selected mode has no PON authentication configuration.');
				if (!/^[\x20-\x7e]{0,24}$/.test(values.loid) || !/^[\x20-\x7e]{0,12}$/.test(values.loid_password))
					return _('Use printable ASCII for LOID (up to 24 bytes) and LOID password (up to 12 bytes).');
				if (values.vendor_choice === 'custom' && !/^[\x20-\x7e]{4}$/.test(values.vendor_id))
					return _('Vendor ID must contain exactly four printable ASCII characters.');
				if (modeFor(line(), values.mode).startsWith('epon-'))
					return null;
				if (values.serial_number && !/^(?:[\da-f]{16}|[a-z\d]{4}[\da-f]{8})$/i.test(values.serial_number))
					return _('Enter a valid PON serial number.');
				const reg = values.registration_id;
				const gpon = modeFor(line(), values.mode) === 'gpon';
				if (reg && !/^(?:hex:)?[\da-f]{72}$/i.test(reg) &&
					(reg.startsWith('hex:') || !/^[\x20-\x7e]*$/.test(reg) ||
						reg.replace(/^text:/, '').length > (gpon ? 10 : 36)))
					return _('Registration ID must be printable ASCII and within the %d-byte limit, or a 72-digit hexadecimal value.').format(gpon ? 10 : 36);
			}
			if (step === 1) {
				if (values.vlan && !validVlan(values.vlan))
					return _('Internet VLAN must be between 1 and 4094.');
				if (values.proto === 'pppoe' && !values.username.trim())
					return _('Enter the PPPoE username.');
			}
			if (step === 2 && ['dedicated', 'shared'].includes(values.iptv)) {
				if (!ports.includes(values.port))
					return _('Select a LAN port for IPTV.');
				if (!validVlan(values.upstream) || (values.multicast && !validVlan(values.multicast)) ||
					(values.iptv === 'shared' && values.localTag && !validVlan(values.localTag)))
					return _('IPTV VLAN IDs must be between 1 and 4094.');
				if (values.vlan && [values.upstream, values.multicast].some(vid => Number(vid) === Number(values.vlan)))
					return _('Internet and IPTV must use different PON VLANs.');
				const uplink = line().section.device;
				if ([values.upstream, values.multicast].filter(Boolean).some(vid => occupied(uplink, String(Number(vid)))) ||
					(values.iptv === 'shared' && occupied(values.port, String(Number(values.localTag || values.upstream)))))
					return _('An IPTV VLAN is already in use by another network device.');
			}
			return null;
		}

		function stage() {
			const current = line();
			const mode = modeFor(current, values.mode);
			setOptions('pon', current.section['.name'], { mode: values.mode });
			if (!mode.startsWith('epon-'))
				setOptions('pon', current.section['.name'], {
					serial_number: values.serial_number, registration_id: values.registration_id
				});
			setOptions('pon', authSection(current, values.mode)['.name'], {
				loid: values.loid, loid_password: values.loid_password, vendor_id: values.vendor_id
			});
			const uplink = current.section.device;
			const device = values.vlan ? uplink + '.' + Number(values.vlan) : uplink;
			ensureSection('wan', 'interface', { proto: values.proto, device, ifname: '' });
			if (values.proto === 'pppoe')
				setOptions(networkConfig, 'wan', {
					username: values.username, password: values.password,
					ipv6: uci.get(networkConfig, 'wan6') ? '1' : 'auto'
				});
			else if (wan.proto === 'pppoe')
				setOptions(networkConfig, 'wan', { username: '', password: '', ipv6: '' });

			if (uci.get(networkConfig, 'wan6', 'proto') === 'dhcpv6')
				setOptions(networkConfig, 'wan6', { device: '@wan', ifname: '' });
			writeIptv(safeBridge ? bridge : null, old, {
				...values, upstream: String(Number(values.upstream)),
				multicast: values.multicast ? String(Number(values.multicast)) : '',
				localTag: String(Number(values.localTag || values.upstream))
			}, uplink);
		}

		function showError(message) {
			L.dom.content(feedback, message || '');
			feedback.hidden = !message;
		}

		async function apply() {
			const pending = await pendingChanges();
			if (Object.values(pending).some(changes => changes.length))
				throw new Error(_('Apply or revert the existing LuCI changes first, then reopen this wizard.'));
			stage();
			await uci.save();
			const changes = await pendingChanges();
			if (Object.values(changes).some(items => items.length))
				ui.changes.apply(true);
			else
				ui.addNotification(null, E('p', {}, _('These settings are already applied.')));
		}

		function draw() {
			for (const id of Object.keys(inputs))
				delete inputs[id];
			showError('');
			const content = [registration, internet, iptv, review][step]();
			const back = E('button', {
				'type': 'button', 'class': 'btn cbi-button',
				'disabled': step === 0 ? '' : null,
				'click': () => { read(); step--; draw(); }
			}, _('Back'));
			const next = E('button', {
				'type': 'button', 'class': 'btn cbi-button cbi-button-positive',
				'click': ui.createHandlerFn(null, async () => {
					read();
					const error = validate();
					if (error) {
						showError(error);
						return;
					}
					if (step < 3) {
						step++;
						draw();
					} else {
						try {
							await apply();
						} catch (err) {
							showError(err.message);
						}
					}
				})
			}, step === 3 ? _('Save & Apply') : _('Next'));
			L.dom.content(panel, [
				E('h3', {}, _('%d of %d · %s').format(step + 1, titles.length, titles[step])),
				...content, feedback,
				E('div', { 'class': 'cbi-page-actions' }, [back, ' ', next])
			]);
		}

		draw();
		return E('div', {}, [heading, panel]);
	}
});
