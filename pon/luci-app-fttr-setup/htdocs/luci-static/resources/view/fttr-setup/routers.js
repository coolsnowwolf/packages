'use strict';
'require view';
'require fttr-setup.common as fttr';
'require rpc';

const { card, point, errors } = fttr;
const saveDhcp = rpc.declare({
	object: 'fttr-setup', method: 'save_dhcp',
	params: [ 'enabled', 'start', 'limit', 'lease', 'provisioning', 'bridge', 'mode' ]
});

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

return view.extend({
	render() {
		let dhcpPanel;
		return fttr.page(_('Sub-router Management'), (data, state) => [
			wifi(data), dhcpPanel ||= dhcpSettings(data.dhcp, state.refresh)
		]);
	},
	handleSave: null,
	handleSaveApply: null,
	handleReset: null
});
