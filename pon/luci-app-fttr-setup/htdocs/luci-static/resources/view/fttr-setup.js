'use strict';
'require view';
'require rpc';
'require poll';
'require ui';

const status = rpc.declare({ object: 'fttr-setup', method: 'status', nobatch: true });
const apply = rpc.declare({ object: 'fttr-setup', method: 'apply', params: [ 'serial' ] });
const applyAll = rpc.declare({ object: 'fttr-setup', method: 'apply_all', params: [ 'serials' ] });
const rename = rpc.declare({ object: 'fttr-setup', method: 'rename', params: [ 'serial', 'name' ] });
const saveDhcp = rpc.declare({
	object: 'fttr-setup', method: 'save_dhcp',
	params: [ 'enabled', 'start', 'limit', 'lease', 'provisioning', 'bridge', 'mode' ]
});
const pages = {
	overview: _('Network Management'),
	routers: _('Sub-router Management'),
	fiber: _('Module Information')
};
const errors = {
	zte_mesh_unavailable: _('The ZTE Mesh controller is not enabled.'),
	zte_mesh_sync_failed: _('ZTE Mesh synchronization failed. Check the controller service.'),
	service_unavailable: _('The FTTR service is unavailable.'),
	device_offline: _('The sub-router is offline.'),
	unsupported_device: _('Configure this sub-router in the advanced FTTR interface first.'),
	no_wifi: _('The main router has no enabled LAN access point.'),
	unsupported_security: _('The main router uses a Wi-Fi security mode unsupported by FTTR.'),
	missing_template: _('Select a Wi-Fi template in the advanced FTTR interface first.'),
	ambiguous_template: _('The FTTR template must have exactly one Wi-Fi entry per frequency band.'),
	pending_config: _('Apply or discard pending FTTR configuration changes first.'),
	invalid_config: _('The FTTR service rejected the proposed Wi-Fi configuration.'),
	save_failed: _('Could not save the FTTR configuration.'),
	reload_failed: _('Wi-Fi settings were saved. The FTTR service could not reload them yet.'),
	sync_failed: _('Wi-Fi settings were saved. The FTTR service could not start synchronization.')
};
const syncStates = {
	mesh_name_match: _('Wi-Fi names synchronized (Mesh)'),
	mesh_drift: _('Wi-Fi names differ (Mesh)'),
	mesh_waiting: _('Waiting for Mesh report'),
	verified: _('Sync successful √'),
	accepted_unverified: _('Waiting for verification'),
	waiting_management: _('Waiting for management connection'),
	stale_management: _('Waiting for management connection'),
	pending: _('Synchronizing...'),
	drift: _('Settings differ'),
	attention_required: _('Needs attention')
};
const pushConfigLabel = _('Push Configuration');
const syncAllLabel = _('Sync All Sub-routers');

function card(title, body) {
	return E('section', { class: 'fttr-card' }, [ E('h3', {}, title), body ]);
}

function point(label, value) {
	return E('div', { class: 'fttr-point' }, [
		E('span', {}, label), E('strong', {}, value ?? '—')
	]);
}

function power(value) {
	return Number.isFinite(value) ? '%.1f dBm'.format(value) : '—';
}

function badge(online) {
	return E('span', { class: online ? 'fttr-online' : 'fttr-offline' },
		online ? _('Online') : _('Offline'));
}

function routerIcon() {
	return E('span', { class: 'fttr-router-icon', 'aria-hidden': 'true' });
}

function topology(data) {
	const routers = data.routers || [];
	return card(_('Network Topology'), E('div', { class: 'fttr-diagram' }, [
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
	]));
}

function wifi(data) {
	const profiles = data.profiles || {};
	const bands = [ '2g', '5g' ].filter(band => profiles[band]);
	const values = E('div', { class: 'fttr-points' }, bands.map(band => {
		const profile = profiles[band];
		const frequency = band === '2g' ? '2.4 GHz' : '5 GHz';
		return point(frequency, [ profile.ssid, profile.encryption === 'none' ? _('Open') :
			profile.encryption ].join(' · '));
	}));
	return card(_('Wi-Fi from Main Router'), E('div', {}, [
		bands.length ? values : E('p', {}, errors.no_wifi),
		E('p', { class: 'fttr-note' },
			_('Sync copies the SSID, security and password of the first enabled LAN access point on each band.'))
	]));
}

function deviceTable(data, action, editName) {
	const routers = data.routers || [];
	const online = routers.filter(router => router.online && router.serial);
	const syncAll = E('button', {
		type: 'button', class: 'btn cbi-button cbi-button-action',
		click: () => action(online, true)
	}, syncAllLabel);
	syncAll.disabled = !online.length || !!action.busy ||
		online.some(router => action.operations.has(router.serial));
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
			_('Sub-router'), _('FTTR Device Name'), _('Status'), _('Optical RX'), _('IP Address'), _('Wi-Fi Sync'), _('Action')
		].map(label => E('th', { class: 'th' }, label)))
	]);
	for (const router of routers) {
		const configured = !!router.sync && router.sync !== 'not_configured';
		const requested = action.operations.get(router.serial);
		const waiting = requested != null && (requested === false ||
			requested !== router.operation || router.phase !== 'completed');
		const verified = router.sync === 'verified' || (router.phase === 'completed' &&
			router.ssids?.length && router.ssids.every(item => item.current && item.state === 'verified'));
		const failed = router.phase === 'completed' && router.ssids?.find(item =>
			item.current && ['failed', 'blocked', 'unknown'].includes(item.state));
		const waitingForManagement = (waiting ? requested === router.operation : !verified && !failed) &&
			['waiting_management', 'stale_management'].includes(router.sync);
		const sync = waitingForManagement ? syncStates.waiting_management :
			waiting ? syncStates.pending : verified ? syncStates.verified :
			failed ? syncStates.attention_required :
			(syncStates[router.sync] || (configured ? _('Waiting to sync') : _('Not configured')));
		const button = E('button', {
			type: 'button', class: 'btn cbi-button cbi-button-action',
			click: () => action([ router ], false)
		}, pushConfigLabel);
		button.disabled = !router.online || !router.serial || !!action.busy || waiting;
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
			E('td', { class: 'td' }, router.ip || '—'),
			E('td', { class: 'td', 'aria-live': 'polite', title: router.sync_source == 'zte_mesh' ? _('Reported SSID names only; passwords are not read back.') : '' }, waitingForManagement ?
				E('span', { class: 'fttr-management-wait' }, [
					sync, E('span', { class: 'fttr-management-spinner', 'aria-hidden': 'true' })
				]) : sync),
			E('td', { class: 'td fttr-device-action' }, button)
		]));
	}
	section.appendChild(E('div', { class: 'fttr-scroll' }, table));
	return section;
}

function summary(data) {
	const routers = data.routers || [];
	const count = routers.filter(router => router.online).length;
	const uptime = data.controller?.uptime;
	return E('div', { class: 'fttr-summary' }, [
		E('div', {}, [
			E('strong', {}, count ? _('FTTR connected') : _('Waiting for sub-router')),
			E('span', {}, _('%d of %d sub-routers online').format(count, routers.length))
		]),
		point(_('Optical Port'), count ? _('Connected') : _('Disconnected')),
		point(_('Connection'), _('Direct fiber')),
		point(_('Uptime'), Number.isFinite(uptime) ? '%t'.format(uptime) : '—')
	]);
}

function fiber(data) {
	const optical = data.controller?.optical;
	const values = [
		point(_('Optical Module'), optical?.model),
		point(_('Optical TX'), power(optical?.tx_power_dbm)),
		point(_('Temperature'), Number.isFinite(optical?.temperature_celsius) ?
			'%.1f °C'.format(optical.temperature_celsius) : '—')
	];
	const links = (data.routers || []).map(router =>
		E('div', { class: 'fttr-points fttr-optics-row' }, [
			point(_('Sub-router'), router.name || router.serial),
			point(_('Optical RX'), power(router.rx)),
			point(_('Optical TX'), power(router.tx)),
			point(_('Interface'), router.port)
		]));
	return card(_('Module Information'), E('div', {}, [
		E('div', { class: 'fttr-points' }, values), ...links
	]));
}

function dhcpSettings(config, refresh) {
	if (!config)
		return card(_('Sub-module Service Settings'), E('p', {}, errors.service_unavailable));

	const input = (type, value, attributes = {}) => E('input',
		Object.assign({ type, value, class: 'cbi-input-text' }, attributes));
	const enabled = input('checkbox', '');
	const provisioning = input('checkbox', '');
	const bridge = input('checkbox', '');
	enabled.checked = config.enabled;
	provisioning.checked = config.provisioning;
	bridge.checked = config.bridge;
	const start = input('number', config.start, { min: 1, required: '' });
	const limit = input('number', config.limit, { min: 1, required: '' });
	const lease = input('text', config.lease, { required: '', pattern: '[0-9]+[smhd]?' });
	const mode = E('select', { class: 'cbi-input-select' }, [
		E('option', { value: 'auto' }, _('Automatic')),
		E('option', { value: 'manual' }, _('Manual'))
	]);
	mode.value = config.mode;
	const row = (label, control) => E('label', { class: 'fttr-setting' }, [ E('span', {}, label), control ]);
	const message = E('p', { role: 'status', class: 'fttr-feedback' });
	const submit = E('button', { type: 'submit', class: 'btn cbi-button-action' }, _('Save & Apply'));
	const form = E('form', { class: 'fttr-dhcp-form' }, [
		row(_('Enable management DHCP'), enabled),
		row(_('DHCP start offset'), start),
		row(_('DHCP address limit'), limit),
		row(_('DHCP lease time'), lease),
		row(_('Enable provisioning'), provisioning),
		row(_('Bridge unsupported ONUs'), bridge),
		row(_('Synchronization mode'), mode),
		E('div', { class: 'right' }, [ submit ]),
		message
	]);
	form.addEventListener('submit', async event => {
		event.preventDefault();
		if (submit.disabled)
			return;
		submit.disabled = true;
		try {
			const result = await saveDhcp(enabled.checked, start.value, limit.value, lease.value,
				provisioning.checked, bridge.checked, mode.value);
			message.textContent = result.saved ?
				(result.applying ? _('Settings saved. Applying management DHCP…') : _('Settings saved.')) :
				(errors[result.error] || _('Could not apply FTTR settings.'));
			if (result.saved)
				refresh();
		} catch (error) {
			message.textContent = _('Could not apply FTTR settings.');
		} finally {
			submit.disabled = false;
		}
	});
	return card(_('Sub-module Service Settings'), form);
}

function downstreamPorts(ports) {
	return card(_('FTTR Downstream Ports'), ports?.length ?
		E('div', { class: 'fttr-port-grid' }, ports.map(port => {
			const bytes = value => Number.isFinite(value) ? '%1024.1mB'.format(value) : '—';
			const state = port.carrier == null ? _('Unknown') :
				port.carrier ? _('Connected') : _('Disconnected');

			return E('div', { class: 'fttr-port' + (port.carrier ? ' fttr-port-up' : '') }, [
				E('strong', { class: 'fttr-port-title' }, port.name),
				E('div', { class: 'fttr-port-link' }, [
					E('img', { src: L.resource('icons/port_' + (port.carrier ? 'up' : 'down') + '.svg'), alt: '' }),
					E('span', {}, state)
				]),
				E('div', { class: 'fttr-port-indicator', 'aria-hidden': 'true' }),
				E('div', { class: 'fttr-port-counters' }, [
					E('div', { title: _('Transmitted bytes') }, '▲ ' + bytes(port.tx)),
					E('div', { title: _('Received bytes') }, '▼ ' + bytes(port.rx))
				])
			]);
		})) : E('p', {}, _('No downstream interfaces detected.')));
}

return view.extend({
	render: function() {
		const routes = Object.fromEntries(Object.keys(pages).map(name =>
			[new URL(L.url('admin', 'fttr-setup', name), location.href).pathname, name]));
		const pageFor = url => url.origin === location.origin ? routes[url.pathname.replace(/\/{2,}/g, '/')] : null;
		let current = pageFor(new URL(location.href)) || 'overview';
		const pane = E('div', { class: 'fttr-pane' });
		const pageLabel = E('p', { class: 'fttr-page-label' }, pages[current]);
		const feedback = E('div', { role: 'status', 'aria-live': 'polite', class: 'fttr-feedback' });
		const freshness = E('p', { role: 'status', class: 'fttr-feedback' });
		const cacheKey = 'fttr-setup-status-v2:' + (L.env.sessionid || '').slice(-8);
		let data;
		let pendingStatus;
		let dhcpPanel;
		let revision = 0;
		try {
			const cached = JSON.parse(sessionStorage.getItem(cacheKey));
			if (cached && Date.now() - cached.at < 30000 && Array.isArray(cached.data?.routers))
				data = cached.data;
		} catch (error) {
			// The page also works when browser storage is unavailable.
		}
		const render = data => {
			const sections = {
				overview: () => [ summary(data), topology(data), deviceTable(data, synchronize, editName) ],
				routers: () => [ wifi(data), dhcpPanel ||= dhcpSettings(data.dhcp, refresh) ],
				fiber: () => [ summary(data), fiber(data), downstreamPorts(data.ports) ]
			};
			pane.replaceChildren(...(data.error ? [
				E('p', { class: 'alert-message warning' }, errors[data.error] || errors.service_unavailable)
			] : (sections[current] || sections.overview)()));
		};
		const changePage = name => {
			if (current !== name)
				dhcpPanel = null;
			current = name;
			pageLabel.textContent = pages[name];
			for (const link of document.querySelectorAll('a[href]')) {
				const target = pageFor(new URL(link.href, location.href));
				if (!target)
					continue;
				const active = target === name;
				link.classList.toggle('active', active);
				link.closest('li')?.classList.toggle('active', active);
				if (active)
					link.setAttribute('aria-current', 'page');
				else
					link.removeAttribute('aria-current');
			}
			if (data)
				render(data);
			window.scrollTo(0, 0);
		};
		const update = snapshot => {
			render(snapshot);
			data = snapshot;
			try {
				sessionStorage.setItem(cacheKey, JSON.stringify({ at: Date.now(), data }));
			} catch (error) {
				// Storage is optional.
			}
		};
		const refresh = () => {
			if (!pendingStatus && !synchronize.busy) {
				const requestedRevision = revision;
				pendingStatus = status().then(snapshot => {
					if (requestedRevision !== revision)
						return;
					if (!Array.isArray(snapshot?.routers))
						throw new Error('FTTR status unavailable');
					for (const router of snapshot.routers) {
						const operation = synchronize.operations.get(router.serial);
						if (operation && (router.operation > operation ||
						    (router.operation === operation && router.phase === 'completed')))
							synchronize.operations.delete(router.serial);
					}
					freshness.textContent = '';
					update(snapshot);
				}).catch(() => {
					if (data)
						freshness.textContent = _('Refresh failed. Showing the last known FTTR status.');
					else
						render({ error: 'service_unavailable' });
				}).finally(() => {
					pendingStatus = null;
				});
			}
			return pendingStatus;
		};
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
					revision++;
					if (data)
						update(Object.assign({}, data, { routers: data.routers.map(item =>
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
			ui.showModal(label, [
				E('p', {}, message),
				E('div', { class: 'right fttr-sync-actions' }, [
					E('button', { class: 'btn', click: ui.hideModal }, _('Cancel')),
					E('button', { class: 'btn cbi-button-action', click: async () => {
						ui.hideModal();
						synchronize.busy = true;
						for (const router of routers)
							synchronize.operations.set(router.serial, false);
						revision++;
						if (data)
							render(data);
						feedback.replaceChildren();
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
								feedback.appendChild(E('p', {}, all ? name(router) + ' — ' + reason : reason));
							}
						}
						synchronize.busy = false;
						if (data)
							render(data);
						if (pendingStatus)
							await pendingStatus;
						await refresh();
					} }, label)
				])
			]);
		};
		synchronize.operations = new Map();
		if (data)
			render(data);
		else
			pane.appendChild(E('p', { role: 'status' }, _('Loading FTTR status…')));
		document.addEventListener('click', event => {
			if (event.defaultPrevented || event.button !== 0 || event.ctrlKey ||
			    event.metaKey || event.shiftKey || event.altKey)
				return;
			const link = event.target.closest('a[href]');
			if (!link || link.target || link.hasAttribute('download'))
				return;
			const url = new URL(link.href, location.href);
			const destination = pageFor(url);
			if (!destination || url.search || url.hash)
				return;
			event.preventDefault();
			if (destination !== current) {
				history.pushState(null, '', url);
				changePage(destination);
			}
		});
		window.addEventListener('popstate', () => {
			const destination = pageFor(new URL(location.href));
			if (destination)
				changePage(destination);
		});
		setTimeout(refresh, 0);
		poll.add(refresh, 10);
		return E('div', { class: 'fttr-simple' }, [
			E('link', { rel: 'stylesheet', href: L.resource('fttr-setup/ports.css') + '?v=17' }),
			E('h2', {}, _('FTTR Setup')),
			pageLabel,
			feedback, freshness, pane
		]);
	},
	handleSave: null,
	handleSaveApply: null,
	handleReset: null
});
