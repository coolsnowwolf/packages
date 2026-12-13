'use strict';
'require view';
'require fttr-setup.common as fttr';

const { card, point, power, summary } = fttr;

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
	render() {
		return fttr.page(_('Module Information'), data => [
			summary(data), fiber(data), downstreamPorts(data.ports)
		]);
	},
	handleSave: null,
	handleSaveApply: null,
	handleReset: null
});
