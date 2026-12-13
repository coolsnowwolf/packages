'use strict';
'require view';
'require fttr-setup.common as fttr';
'require rpc';
'require ui';
'require validation';

const { power, summary, errors } = fttr;
const apply = rpc.declare({ object: 'fttr-setup', method: 'apply', params: [ 'serial' ] });
const applyAll = rpc.declare({ object: 'fttr-setup', method: 'apply_all', params: [ 'serials' ] });
const rename = rpc.declare({ object: 'fttr-setup', method: 'rename', params: [ 'serial', 'name' ] });
const syncStates = {
	mesh_drift: _('Wi-Fi names differ (Mesh)'),
	mesh_waiting: _('Waiting for Mesh report'),
	accepted_unverified: _('Waiting for verification'),
	waiting_management: _('Waiting for management connection'),
	stale_management: _('Waiting for management connection'),
	pending: _('Synchronizing...'),
	drift: _('Settings differ'),
	attention_required: _('Needs attention')
};
const pushConfigLabel = _('Push Configuration');
const syncAllLabel = _('Sync All Sub-routers');

function badge(online) {
	return E('span', { class: online ? 'fttr-online' : 'fttr-offline' },
		online ? _('Online') : _('Offline'));
}

function managementLink(ip) {
	if (typeof ip !== 'string' || !ip || ip === '0.0.0.0' || ip === '::')
		return '—';

	const v4 = validation.parseIPv4(ip);
	const host = v4 ? v4.join('.') : validation.parseIPv6(ip) ? '[' + ip + ']' : null;
	return host ? E('a', {
		class: 'fttr-device-ip', href: 'http://' + host + '/',
		target: '_blank', rel: 'noopener noreferrer'
	}, ip) : '—';
}

function routerIcon() {
	return E('span', { class: 'fttr-router-icon', 'aria-hidden': 'true' });
}

function topology(data) {
	const routers = data.routers || [];
	const offload = data.offload || {};
	const states = {
		enabled: _('Enabled'),
		disabled: _('Disabled'),
		inactive: _('Inactive'),
		waiting: _('Waiting for sub-router'),
		unsupported: _('Not supported')
	};
	const header = E('div', { class: 'fttr-card-header' }, [
		E('h3', {}, _('Network Topology')),
		E('span', {
			class: 'fttr-acceleration' + (offload.state === 'enabled' ? ' fttr-online' : ''),
			title: (offload.ports || []).join(', ')
		}, _('FTTR acceleration: %s').format(states[offload.state] || _('Unknown')))
	]);
	const diagram = E('div', { class: 'fttr-diagram' }, [
		E('div', { class: 'fttr-controller' }, [
			routerIcon(), E('strong', {}, _('FTTR Main Router')),
			E('span', {}, data.controller?.model || '')
		]),
		routers.length ? E('div', { class: 'fttr-fiber-label' }, _('Direct fiber connection')) : '',
		routers.length ? E('div', { class: 'fttr-branches' }, routers.map(router =>
			E('div', { class: 'fttr-branch' }, [
				routerIcon(), E('strong', {}, router.alias || router.name || router.model || _('Sub-router')),
				badge(router.online)
			]))) : E('p', {}, _('No sub-router detected.'))
	]);
	return E('section', { class: 'fttr-card' }, [ header, diagram ]);
}

function deviceTable(data, action, editName, busy) {
	const routers = data.routers || [];
	const online = routers.filter(router => router.online && router.serial);
	const syncAll = E('button', {
		type: 'button', class: 'btn cbi-button cbi-button-action',
		click: () => action(online, true)
	}, syncAllLabel);
	syncAll.disabled = !online.length || busy ||
		online.some(router => action.operations.has(router.serial) || router.sync === 'pending');
	const section = E('section', { class: 'fttr-card' });
	const heading = E('h3', {}, _('Sub-router List'));
	if (!routers.length) {
		section.append(
			E('div', { class: 'fttr-card-header' }, [ heading, syncAll ]),
			E('p', {}, _('No sub-router detected.'))
		);
		return section;
	}
	const table = E('table', { class: 'table' }, [
		E('tr', { class: 'fttr-device-table-header' }, [
			E('td', { colspan: 6 }, heading),
			E('td', { class: 'fttr-device-action' }, syncAll)
		]),
		E('tr', { class: 'tr table-titles' }, [
			_('Sub-router'), _('FTTR Device Name'), _('Status'), _('Optical RX'), _('IP Address'), _('Configuration Sync'), _('Action')
		].map(label => E('th', { class: 'th' }, label)))
	]);
	for (const router of routers) {
		const configured = !!router.sync && router.sync !== 'not_configured';
		const requested = action.operations.get(router.serial);
		const waiting = requested != null && (requested === false ||
			requested !== router.operation || router.phase !== 'completed');
		const mesh = router.sync_source === 'zte_mesh';
		const verified = router.online && (mesh ? router.sync === 'mesh_name_match' :
			router.sync === 'verified' || (router.phase === 'completed' &&
			router.ssids?.length && router.ssids.every(item => item.current && item.state === 'verified')));
		const failed = !mesh && router.phase === 'completed' && router.ssids?.find(item =>
			item.current && ['failed', 'blocked', 'unknown'].includes(item.state));
		const waitingForManagement = (waiting ? requested === router.operation : !verified && !failed) &&
			['waiting_management', 'stale_management'].includes(router.sync);
		const sync = waitingForManagement ? syncStates.waiting_management :
			waiting ? syncStates.pending : verified ? E('span', { class: 'fttr-synced' }, [
				_('Configuration synchronized'),
				E('span', { class: 'fttr-check', 'aria-hidden': 'true' })
			]) :
			failed ? syncStates.attention_required :
			(syncStates[router.sync] || (configured ? _('Waiting to sync') : _('Not configured')));
		const button = E('button', {
			type: 'button', class: 'btn cbi-button cbi-button-action',
			click: () => action([ router ], false)
		}, pushConfigLabel);
		button.disabled = !router.online || !router.serial || busy || waiting || router.sync === 'pending';
		const edit = E('button', {
			type: 'button', class: 'fttr-device-name',
			click: () => editName(router)
		}, router.alias || _('Set name'));
		table.appendChild(E('tr', { class: 'tr' }, [
			E('td', { class: 'td' }, [ E('strong', {}, router.name || router.model || _('Sub-router')),
				E('small', { class: 'fttr-serial' }, router.serial || '') ]),
			E('td', { class: 'td' }, router.serial ? edit : '—'),
			E('td', { class: 'td' }, badge(router.online)),
			E('td', { class: 'td' }, power(router.rx)),
			E('td', { class: 'td' }, managementLink(router.ip)),
			E('td', { class: 'td', 'aria-live': 'polite', title: mesh ? _('Reported SSID names only; passwords are not read back.') : '' }, waitingForManagement ?
				E('span', { class: 'fttr-management-wait' }, [
					sync, E('span', { class: 'fttr-management-spinner', 'aria-hidden': 'true' })
				]) : sync),
			E('td', { class: 'td fttr-device-action' }, button)
		]));
	}
	section.appendChild(E('div', { class: 'fttr-scroll' }, table));
	return section;
}

return view.extend({
	render() {
		let page;
		const editName = router => {
			const input = E('input', {
				type: 'text', class: 'cbi-input-text', maxlength: 32,
				'aria-label': _('FTTR Device Name'), value: router.alias || ''
			});
			const message = E('p', { role: 'status' }, _('Changes are saved automatically.'));
			let saved = input.value;
			let timer;
			let pending;
			const save = () => {
				clearTimeout(timer);
				if (pending)
					return pending;
				const name = input.value.trim();
				if (name === saved)
					return Promise.resolve(true);

				message.textContent = _('Saving device name…');
				pending = rename(router.serial, name).then(result => {
					if (!result.saved) {
						message.textContent = result.error === 'invalid_name' ?
							_('Enter a device name of up to 32 characters.') : _('Could not save the device name.');
						return false;
					}
					saved = name;
					message.textContent = _('Device name saved.');
					page.update(Object.assign({}, page.data, { routers: page.data.routers.map(item =>
						item.serial === router.serial ? Object.assign({}, item, { alias: name }) : item) }));
					return true;
				}).catch(() => {
					message.textContent = _('Could not save the device name.');
					return false;
				}).finally(() => {
					pending = null;
					if (input.value.trim() !== name)
						timer = setTimeout(save, 700);
				});
				return pending;
			};
			const finish = async () => {
				input.disabled = true;
				const previous = pending;
				if (previous)
					await previous;
				if (await save()) {
					ui.hideModal();
				} else {
					input.disabled = false;
					input.focus();
				}
			};
			input.addEventListener('input', event => {
				clearTimeout(timer);
				if (!event.isComposing)
					timer = setTimeout(save, 700);
			});
			input.addEventListener('compositionend', () => {
				clearTimeout(timer);
				timer = setTimeout(save, 700);
			});
			input.addEventListener('keydown', event => {
				if (event.key === 'Enter' && !event.isComposing) {
					event.preventDefault();
					finish();
				}
			});
			ui.showModal(_('Edit Device Name'), [
				input, E('p', {}, _('Leave blank to use the original name.')), message,
				E('div', { class: 'right' }, [
					E('button', { type: 'button', class: 'btn', click: finish }, _('Close'))
				])
			]);
			input.focus();
			input.select();
		};
		const synchronize = (routers, all) => {
			const name = router => router.alias || router.name || router.serial;
			const label = all ? syncAllLabel : pushConfigLabel;
			const message = all ?
				_('Copy the main router Wi-Fi settings to all %d online sub-routers? Connected Wi-Fi clients may need to reconnect.').format(routers.length) :
				_('Copy the main router Wi-Fi settings to %s? Connected Wi-Fi clients may need to reconnect.').format(name(routers[0]));
			const enableMesh = routers.some(router => router.enable_mesh);
			ui.showModal(label, [
				E('p', {}, message),
				enableMesh ? E('p', {}, _('This will enable ZTE Mesh and keep compatible sub-routers in sync with the main router Wi-Fi.')) : '',
				E('div', { class: 'right fttr-sync-actions' }, [
					E('button', { class: 'btn', click: ui.hideModal }, _('Cancel')),
					E('button', { class: 'btn cbi-button-action', click: async () => {
						ui.hideModal();
						for (const router of routers)
							synchronize.operations.set(router.serial, false);
						page.busy = true;
						page.update(page.data);
						page.feedback.replaceChildren();
						let response;
						try {
							response = all ? await applyAll(routers.map(router => router.serial)) :
								await apply(routers[0].serial);
						} catch (error) {
							response = { error: 'sync_failed' };
						}
						for (const router of routers) {
							const result = all ? response?.results?.[router.serial.toUpperCase()] ?? response : response;
							if (result?.started && result.operation) {
								synchronize.operations.set(router.serial, result.operation);
							} else {
								synchronize.operations.delete(router.serial);
								const reason = errors[result?.error] || errors.sync_failed;
								page.feedback.appendChild(E('p', {}, all ? name(router) + ' — ' + reason : reason));
							}
						}
						await page.resume();
					} }, label)
				])
			]);
		};
		synchronize.operations = new Map();
		return fttr.page(_('Network Management'), (data, state) => {
			page = state;
			for (const router of data.routers) {
				const operation = synchronize.operations.get(router.serial);
				if (operation && (!router.online || router.operation > operation ||
				    (router.operation === operation && router.phase === 'completed') ||
				    (router.sync_source === 'zte_mesh' && !router.operation)))
					synchronize.operations.delete(router.serial);
			}
			return [ summary(data), topology(data), deviceTable(data, synchronize, editName, page.busy) ];
		});
	},
	handleSave: null,
	handleSaveApply: null,
	handleReset: null
});
