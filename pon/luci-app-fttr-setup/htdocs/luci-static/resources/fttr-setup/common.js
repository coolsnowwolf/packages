'use strict';
'require baseclass';
'require rpc';
'require poll';

const status = rpc.declare({ object: 'fttr-setup', method: 'status', nobatch: true });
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

// Each LuCI view owns its content and its pending requests.
function page(title, sections) {
	const feedback = E('div', { role: 'status', 'aria-live': 'polite', class: 'fttr-feedback' });
	const freshness = E('p', { role: 'status', class: 'fttr-feedback' });
	const pane = E('div', { class: 'fttr-pane' }, [
		E('p', { role: 'status' }, _('Loading FTTR status…'))
	]);
	let revision = 0;
	let pending;
	const state = {
		feedback,
		update(data) {
			revision++;
			state.data = data;
			pane.replaceChildren(...sections(data, state));
		},
		async resume() {
			// Discard any poll started before the configuration change.
			await pending;
			state.busy = false;
			return state.refresh();
		},
		refresh() {
			if (pending || state.busy)
				return pending;
			const requested = revision;
			pending = status().then(data => {
				if (requested !== revision)
					return;
				if (!Array.isArray(data?.routers))
					throw new Error('FTTR status unavailable');
				freshness.textContent = '';
				state.update(data);
			}).catch(() => {
				if (state.data)
					freshness.textContent = _('Refresh failed. Showing the last known FTTR status.');
				else
					pane.replaceChildren(E('p', { class: 'alert-message warning' }, errors.service_unavailable));
			}).finally(() => { pending = null; });
			return pending;
		}
	};
	state.refresh();
	poll.add(state.refresh, 10);
	return E('div', { class: 'fttr-simple' }, [
		E('link', { rel: 'stylesheet', href: L.resource('fttr-setup/ports.css') + '?v=21' }),
		E('h2', {}, _('FTTR Setup')),
		E('p', { class: 'fttr-page-label' }, title),
		feedback, freshness, pane
	]);
}

return baseclass.extend({ page, card, point, power, summary, errors });
