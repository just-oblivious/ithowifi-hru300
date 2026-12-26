// SPDX-License-Identifier: GPL-3.0-or-later
// A dashboard card for Home Assistant that draws an HRU ECO 300 with Duo Zone and its live values.
// docs/user/home-assistant.md tells how to install it.
//
// Left is outside, right is the house. Outside air (top left) and extract air (top right) cross in the heat exchanger
// and leave as supply air (bottom right) and exhaust air (bottom left). The bypass takes extract air around the
// exchanger, and the frost valve mixes room air into the outside air. The supply air goes to the living zone and the
// sleeping zone. The card doesn't draw the valves of the zones, because the original firmware of the fan doesn't
// report their positions.
//
// The card only reads entities. A value that is missing or isn't a number shows as "–".

const VERSION = "1";

// The entity IDs that Home Assistant gives to the entities of the add-on. Change them under `entities:` in the card.
const DEFAULTS = {
	mode: "sensor.hru_300_operating_mode",
	fault: "sensor.hru_300_fault_code",
	speed: "sensor.hru_300_absolute_fan_speed",
	rpm: "sensor.hru_300_fan_speed",
	outside: "sensor.hru_300_outside_air_temperature",
	supply: "sensor.hru_300_supply_temperature",
	extract: "sensor.hru_300_extract_temperature",
	exhaust: "sensor.hru_300_exhaust_temperature",
	bypass: "sensor.hru_300_bypass",
	frost: "sensor.hru_300_frost_valve",
	filter_days: "sensor.hru_300_filter_days",
	filter_cleanings: "sensor.hru_300_filter_cleanings",
	runtime: "sensor.hru_300_run_time",
	co2_living: "sensor.hru_300_living_zone_co2",
	co2_sleeping: "sensor.hru_300_sleeping_zone_co2",
};

// Every text that the card shows, except the modes.
const LABELS = {
	outside: "Outside air",
	extract: "Extract air",
	exhaust: "Exhaust air",
	supply: "Supply air",
	living: "Living zone",
	sleeping: "Sleeping zone",
	bypass: "Bypass",
	frost: "Frost valve",
	closed: "closed",
	open: "open",
	unavailable: "Unit unavailable",
	fault: "Fault",
	filterCleanNow: "Clean the filter now (W01)",
	filterReplaceNow: "Replace the filter now (W02)",
	filterUnknown: "Filter: unknown",
	filterClean: "Clean the filter in",
	filterReplace: "Replace the filter in",
	day: "day",
	days: "days",
	runTime: "Run time",
};

const MODES = {
	standby: "Standby",
	error: "Error",
	pairing: "Pairing",
	setup: "Set-up",
	heat_recovery: "Heat recovery",
	heat_recovery_balanced: "Heat recovery, balanced",
	frost_protection: "Frost protection",
	frost_protection_reduced: "Frost protection, reduced speed",
	cold_recovery: "Cold recovery",
	summer_bypass: "Summer bypass",
};

// The fan gives the filter warning after FILTER_DAYS days: W01 (clean) after fewer than FILTER_CLEANINGS cleanings since
// the last replacement, and otherwise W02 (replace).
const FILTER_DAYS = 90;
const FILTER_CLEANINGS = 3;

// Geometry (viewBox 400 × 300). Lanes at y 75 (in) and 225 (out), exchanger centered at (200, 150). The diagonals
// run at exactly 45°, so they meet the exchanger's faces square on.
const PATHS = {
	outside: "M16 75 H125 L177.5 127.5 L200 150",
	supply: "M200 150 L222.5 172.5 L275 225 H330",
	// After the supply fan the duct forks into the two zones: living zone up, sleeping zone down. The branches start
	// at the fan's center, so the seam in the flow dashes is hidden behind the fan.
	zone_living: "M302 225 H336 Q348 225 348 213 V207 Q348 195 360 195 H384",
	zone_sleeping: "M302 225 H336 Q348 225 348 237 V243 Q348 255 360 255 H384",
	extract: "M384 75 H275 L222.5 127.5 L200 150",
	exhaust: "M200 150 L177.5 172.5 L125 225 H16",
	bypass: "M290 75 V44 Q290 30 276 30 H154 Q140 30 140 44 V210",
	frost: "M95 112 V83",
};

const fan = (id, x, y) => `
	<g class="fan click" id="${id}" data-key="speed">
		<circle cx="${x}" cy="${y}" r="14" class="fan-ring"/>
		<g class="rotor" style="transform-origin: ${x}px ${y}px">
			${[0, 120, 240].map((a) => `<path transform="rotate(${a} ${x} ${y})"
				d="M${x} ${y} C${x - 5} ${y - 4} ${x - 4} ${y - 11} ${x} ${y - 11} C${x + 3} ${y - 11} ${x + 3} ${y - 5} ${x} ${y} Z"/>`).join("")}
			<circle cx="${x}" cy="${y}" r="2.2"/>
		</g>
	</g>`;

// A filter block across the duct, with a zigzag for the pleats; angle turns it with a sloped duct.
const filterBox = (id, x, y, angle = 0) => `
	<g class="filter click" id="${id}" data-key="filter_days" transform="rotate(${angle} ${x} ${y})">
		<rect x="${x - 4}" y="${y - 12}" width="8" height="24" rx="1.5"/>
		<path d="M${x - 2} ${y - 10} ${[...Array(8)].map((_, i) => `L${i % 2 ? x - 2 : x + 2} ${y - 10 + (i + 1) * 2.5}`).join(" ")}"/>
	</g>`;

// A valve in a vertical duct: a bar that turns from across the duct (closed) to along it (open).
const valve = (id, x, y, key) => `
	<g class="valve click" id="${id}" data-key="${key}" data-x="${x}" data-y="${y}">
		<circle cx="${x}" cy="${y}" r="7.5" class="valve-ring"/>
		<line class="valve-bar" x1="${x - 7}" y1="${y}" x2="${x + 7}" y2="${y}"/>
	</g>`;

const label = (id, key, x, y, anchor, name) => `
	<g class="label click" id="${id}" data-key="${key}">
		<text x="${x}" y="${y}" text-anchor="${anchor}" class="name">${name}</text>
		<text x="${x}" y="${y + 15}" text-anchor="${anchor}" class="value"></text>
	</g>`;

const SVG = `
<svg viewBox="0 0 400 300" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="HRU ECO 300">
	<defs>
		<pattern id="hatch" width="6" height="6" patternUnits="userSpaceOnUse" patternTransform="rotate(45)">
			<line x1="0" y1="0" x2="0" y2="6" class="hatch-line"/>
		</pattern>
	</defs>

	<g class="click" data-key="bypass">
		<path id="bypass-duct" class="duct bypass" d="${PATHS.bypass}"/>
		<path id="bypass-flow" class="flow" d="${PATHS.bypass}"/>
	</g>

	<g class="click" data-key="outside"><path id="outside-duct" class="duct" d="${PATHS.outside}"/></g>
	<g class="click duct-group" data-key="supply">
		<path id="zone-living-duct" class="duct zone" d="${PATHS.zone_living}"/>
		<path id="zone-sleeping-duct" class="duct zone" d="${PATHS.zone_sleeping}"/>
		<path id="supply-duct" class="duct" d="${PATHS.supply}"/>
	</g>
	<g class="click" data-key="extract"><path id="extract-duct" class="duct" d="${PATHS.extract}"/></g>
	<g class="click" data-key="exhaust"><path id="exhaust-duct" class="duct" d="${PATHS.exhaust}"/></g>
	<path class="flow main" d="${PATHS.outside} L222.5 172.5 L275 225 H302"/>
	<path class="flow main" d="${PATHS.zone_living}"/>
	<path class="flow main" d="${PATHS.zone_sleeping}"/>
	<path class="flow main" d="${PATHS.extract} L177.5 172.5 L125 225 H16"/>

	<g class="click" data-key="frost">
		<path id="frost-duct" class="frost-in" d="${PATHS.frost}"/>
		<path id="frost-flow" class="flow" d="${PATHS.frost}"/>
	</g>

	<polygon class="exchanger" points="200,105 245,150 200,195 155,150"/>
	<polygon class="exchanger-hatch" points="200,105 245,150 200,195 155,150"/>

	${filterBox("filter-outside", 159, 109, 45)}
	${filterBox("filter-extract", 241, 109, -45)}
	${fan("fan-exhaust", 44, 225)}
	${fan("fan-supply", 302, 225)}
	${valve("valve-bypass", 290, 52, "bypass")}
	${valve("valve-frost", 95, 97, "frost")}

	${label("lbl-outside", "outside", 16, 47, "start", LABELS.outside)}
	${label("lbl-extract", "extract", 384, 47, "end", LABELS.extract)}
	${label("lbl-exhaust", "exhaust", 16, 251, "start", LABELS.exhaust)}
	${label("lbl-supply", "supply", 288, 251, "middle", LABELS.supply)}
	${label("lbl-living", "co2_living", 384, 166, "end", LABELS.living)}
	${label("lbl-sleeping", "co2_sleeping", 384, 276, "end", LABELS.sleeping)}
	<g class="label click" id="lbl-bypass" data-key="bypass">
		<text x="215" y="20" text-anchor="middle"><tspan class="name">${LABELS.bypass} </tspan><tspan class="value"></tspan></text>
	</g>
	<g class="label click" id="lbl-frost" data-key="frost">
		<text x="95" y="131" text-anchor="middle" class="name">${LABELS.frost}</text>
		<text x="95" y="146" text-anchor="middle" class="value"></text>
	</g>
</svg>`;

const STYLE = `
	ha-card { padding: 12px 16px 12px; }
	.head { display: flex; justify-content: space-between; align-items: center; gap: 12px; }
	.foot { display: flex; justify-content: space-between; align-items: baseline; gap: 8px; }
	.status { display: flex; align-items: center; gap: 10px; min-width: 0; }
	.icon { position: relative; flex: none; width: 40px; height: 40px; border-radius: 50%;
					display: flex; align-items: center; justify-content: center;
					color: var(--hru-status-color); background: color-mix(in srgb, var(--hru-status-color) 20%, transparent); }
	.badge { position: absolute; top: -3px; right: -3px; width: 16px; height: 16px; border-radius: 50%;
					 display: none; align-items: center; justify-content: center; color: #fff;
					 background: var(--hru-badge-color); --mdc-icon-size: 12px; }
	.badge.on { display: flex; }
	.primary { font-weight: 500; font-size: 15px; color: var(--primary-text-color); }
	.secondary { font-size: 13px; color: var(--secondary-text-color); }
	.alert { color: var(--error-color, #db4437); }
	.speed { font-size: 13px; color: var(--secondary-text-color); text-align: right; white-space: nowrap; }
	.foot { font-size: 13px; color: var(--secondary-text-color); }
	.foot .filter-text::before {
		content: ""; display: inline-block; width: 8px; height: 8px; border-radius: 50%;
		margin-right: 6px; background: var(--hru-filter-color, var(--disabled-text-color));
	}
	.head > *, .foot > * { cursor: pointer; }
	svg { display: block; width: 100%; height: auto; margin: 4px 0; overflow: visible; }
	.click { cursor: pointer; }
	text { fill: var(--primary-text-color); font-family: var(--ha-font-family-body, inherit); }
	.name { font-size: 11px; fill: var(--secondary-text-color); }
	.value { font-size: 13px; font-weight: 500; fill: var(--primary-text-color); }
	.duct { fill: none; stroke-width: 12; stroke-linejoin: round; stroke: var(--disabled-text-color); opacity: 0.9; }
	.duct-group { opacity: 0.9; }
	.duct-group .duct { opacity: 1; }
	.duct.bypass { stroke-width: 8; stroke-linecap: butt; }
	.frost-in { fill: none; stroke-width: 6; stroke-linecap: round; stroke: var(--disabled-text-color); }
	.flow { fill: none; stroke: #fff; stroke-width: 2; stroke-linecap: round; stroke-dasharray: 2 10; opacity: 0.75;
					animation: flow var(--hru-flow, 2s) linear infinite; pointer-events: none; }
	.flow.off { display: none; }
	@keyframes flow { to { stroke-dashoffset: -24; } }
	.exchanger { fill: var(--card-background-color, var(--ha-card-background, #fff)); stroke: var(--secondary-text-color); stroke-width: 1.5; }
	.exchanger-hatch { fill: url(#hatch); pointer-events: none; }
	.hatch-line { stroke: var(--divider-color, #ccc); stroke-width: 1.5; }
	.fan-ring { fill: var(--card-background-color, var(--ha-card-background, #fff)); stroke: var(--secondary-text-color); stroke-width: 1.5; }
	.rotor { fill: var(--primary-text-color); transform-box: view-box;
					 animation: spin var(--hru-spin, 1s) linear infinite; }
	.rotor.off { animation-play-state: paused; }
	@keyframes spin { to { transform: rotate(360deg); } }
	.filter rect { fill: var(--hru-filter-color, var(--disabled-text-color)); stroke: var(--secondary-text-color); stroke-width: 1; }
	.filter path { fill: none; stroke: var(--card-background-color, #fff); stroke-width: 1; stroke-linejoin: round; opacity: 0.8; }
	.valve-ring { fill: var(--card-background-color, var(--ha-card-background, #fff)); stroke: var(--secondary-text-color); stroke-width: 1.5; }
	.valve-bar { stroke: var(--primary-text-color); stroke-width: 2.5; stroke-linecap: round; transition: transform 1s; }
	@media (prefers-reduced-motion: reduce) { .flow, .rotor { animation: none; } }
`;

const num = (s) => {
	if (!s) return NaN;
	const v = parseFloat(s.state);
	return Number.isFinite(v) ? v : NaN;
};

// Cold air in blue, warm air in red, split at SPLIT °C. Pale near the split, deeper further from it:
// deepest blue at COLDEST and below, deepest red at WARMEST and above.
const SPLIT = 16;
const COLDEST = -10;
const WARMEST = 30;
const tempColor = (t) => {
	if (!Number.isFinite(t)) return "";
	if (t < SPLIT) {
		const f = Math.min(1, (SPLIT - t) / (SPLIT - COLDEST));
		return `hsl(212, 80%, ${Math.round(66 - f * 32)}%)`;
	}
	const f = Math.min(1, (t - SPLIT) / (WARMEST - SPLIT));
	return `hsl(4, 78%, ${Math.round(68 - f * 30)}%)`;
};

const FILTER_COLORS = { ok: "var(--success-color, #43a047)", W01: "var(--warning-color, #ffa600)", W02: "var(--error-color, #db4437)" };

// Color of the icon in the header.
const MODE_COLORS = {
	heat_recovery: "var(--green-color, #4caf50)",
	heat_recovery_balanced: "var(--green-color, #4caf50)",
	frost_protection: "var(--cyan-color, #00bcd4)",
	frost_protection_reduced: "var(--cyan-color, #00bcd4)",
	cold_recovery: "var(--blue-color, #2196f3)",
	summer_bypass: "var(--blue-color, #2196f3)",
	error: "var(--red-color, #f44336)",
};

const isKnown = (s) => !!s && !["unavailable", "unknown"].includes(s.state);

class Hru300Card extends HTMLElement {
	setConfig(config) {
		this._config = config || {};
		this._entities = { ...DEFAULTS, ...(this._config.entities || {}) };
		this._last = null;
		if (!this.shadowRoot) this.attachShadow({ mode: "open" });
		this.shadowRoot.innerHTML = `
			<style>${STYLE}</style>
			<ha-card>
				<div class="head">
					<div class="status" data-key="mode">
						<div class="icon"><ha-icon icon="mdi:fan"></ha-icon><span class="badge"><ha-icon></ha-icon></span></div>
						<div>
							<div class="primary"></div>
							<div class="secondary"><span class="alert" data-key="fault"></span></div>
						</div>
					</div>
					<div class="speed" data-key="speed"></div>
				</div>
				${SVG}
				<div class="foot">
					<span class="filter-text" data-key="filter_days"></span>
					<span class="runtime" data-key="runtime"></span>
				</div>
			</ha-card>`;
		this.shadowRoot.addEventListener("click", (ev) => {
			const el = ev.composedPath().find((n) => n.dataset && n.dataset.key);
			const entityId = el && this._entities[el.dataset.key];
			if (!entityId) return;
			this.dispatchEvent(new CustomEvent("hass-more-info", { detail: { entityId }, bubbles: true, composed: true }));
		});
		if (this._hass) this._update();
	}

	set hass(hass) {
		this._hass = hass;
		if (this._config) this._update();
	}

	getCardSize() { return 8; }
	getGridOptions() { return { columns: 12, min_columns: 6 }; }
	static getStubConfig() { return {}; }

	_s(key) { return this._hass.states[this._entities[key]]; }

	// Formatted like the rest of HA (locale, unit, precision); "–" when there is no number.
	_fmt(key) {
		const s = this._s(key);
		if (!Number.isFinite(num(s))) return "–";
		if (this._hass.formatEntityState) return this._hass.formatEntityState(s);
		const unit = s.attributes.unit_of_measurement;
		return unit ? `${s.state} ${unit}` : s.state;
	}

	_update() {
		const states = Object.keys(this._entities).map((k) => this._s(k));
		if (this._last && states.every((s, i) => s === this._last[i])) return;
		this._last = states;

		const root = this.shadowRoot;
		const $ = (sel) => root.querySelector(sel);
		const setText = (sel, text) => { const el = $(sel); if (el.textContent !== text) el.textContent = text; };
		const card = $("ha-card");

		// The fan reports only its most serious fault, so a fault hides the filter warning. The counters then tell it.
		const faultState = this._s("fault");
		const code = isKnown(faultState) ? faultState.state : "";
		const days = num(this._s("filter_days"));
		const cleanings = num(this._s("filter_cleanings"));
		const otherFault = !["", "none", "W01", "W02"].includes(code);
		let warning = "";
		if (code === "W01" || code === "W02") warning = code;
		else if (otherFault && days >= FILTER_DAYS) warning = cleanings >= FILTER_CLEANINGS ? "W02" : "W01";

		// Header: the fan's mode (icon colored by it), another fault in red, and a badge for a fault or the filter.
		const mode = this._s("mode");
		const modeKnown = isKnown(mode);
		setText(".primary", modeKnown ? (MODES[mode.state] || mode.state) : LABELS.unavailable);
		card.style.setProperty("--hru-status-color", (modeKnown && MODE_COLORS[mode.state]) || "var(--disabled-text-color, #bdbdbd)");
		setText(".head .alert", otherFault ? `${LABELS.fault} ${code}` : "");
		let badge = null;
		if (otherFault) badge = ["mdi:alert-circle", "var(--red-color, #f44336)"];
		else if (warning === "W02") badge = ["mdi:air-filter", "var(--red-color, #f44336)"];
		else if (warning === "W01") badge = ["mdi:air-filter", "var(--orange-color, #ff9800)"];
		const badgeEl = $(".badge");
		badgeEl.classList.toggle("on", !!badge);
		if (badge) {
			badgeEl.querySelector("ha-icon").setAttribute("icon", badge[0]);
			card.style.setProperty("--hru-badge-color", badge[1]);
		}

		// Header, right: motor speed with the absolute speed in whole percent.
		const pct = num(this._s("speed"));
		const pctText = Number.isFinite(pct) ? `${Math.round(pct)}%` : "";
		const rpmText = this._fmt("rpm");
		setText(".speed", rpmText === "–" ? pctText : pctText ? `${rpmText} (${pctText})` : rpmText);

		// Ducts colored by temperature, temperatures as labels.
		for (const key of ["outside", "supply", "extract", "exhaust"]) {
			$(`#${key}-duct`).style.stroke = tempColor(num(this._s(key)));
			setText(`#lbl-${key} .value`, this._fmt(key));
		}
		// The bypass and the frost valve's inlet carry room air (colored below, with the valves).
		const roomColor = tempColor(num(this._s("extract")));

		// Zones: both branches carry supply air. Each shows the CO₂ of its zone, if there is a sensor for it.
		const supplyColor = tempColor(num(this._s("supply")));
		$("#zone-living-duct").style.stroke = supplyColor;
		$("#zone-sleeping-duct").style.stroke = supplyColor;
		for (const zone of ["living", "sleeping"]) {
			setText(`#lbl-${zone} .value`, this._s(`co2_${zone}`) ? this._fmt(`co2_${zone}`) : "");
		}

		// Fans and airflow: faster with the measured speed, still at 0 or without a value.
		const speed = num(this._s("speed"));
		const moving = Number.isFinite(speed) && speed > 0;
		if (moving) {
			card.style.setProperty("--hru-spin", `${(40 / Math.max(speed, 5)).toFixed(2)}s`);
			card.style.setProperty("--hru-flow", `${(100 / Math.max(speed, 5)).toFixed(2)}s`);
		}
		root.querySelectorAll(".rotor").forEach((r) => r.classList.toggle("off", !moving));
		root.querySelectorAll(".flow.main").forEach((f) => f.classList.toggle("off", !moving));

		// Valves: the bar turns with the percentage. Closed (below 1 %) or unknown, the duct behind it is grey; open, it
		// has the room air's color and gets more solid as the valve opens.
		for (const [key, valveId, ductId, flowId] of [
			["bypass", "valve-bypass", "bypass-duct", "bypass-flow"],
			["frost", "valve-frost", "frost-duct", "frost-flow"],
		]) {
			const valvePct = num(this._s(key));
			const known = Number.isFinite(valvePct);
			const open = known ? Math.min(100, Math.max(0, valvePct)) : 0;
			const v = $(`#${valveId}`);
			v.querySelector(".valve-bar").setAttribute("transform", `rotate(${(open * 0.9).toFixed(1)} ${v.dataset.x} ${v.dataset.y})`);
			const duct = $(`#${ductId}`);
			const isOpen = known && open >= 1;
			duct.style.stroke = isOpen ? roomColor : "";
			duct.style.opacity = isOpen ? (0.35 + 0.65 * open / 100).toFixed(2) : "0.5";
			$(`#${flowId}`).classList.toggle("off", !(moving && isOpen));
		}
		const bypass = num(this._s("bypass"));
		setText("#lbl-bypass .value", Number.isFinite(bypass) ? `${Math.round(bypass)}%` : "–");
		const frost = num(this._s("frost"));
		setText("#lbl-frost .value", !Number.isFinite(frost) ? "–" : frost < 1 ? LABELS.closed : `${Math.round(frost)}% ${LABELS.open}`);

		// Filter: color and text from the warning, otherwise the days until the next one.
		let filterText;
		let filterColor = "";
		if (warning === "W01") { filterText = LABELS.filterCleanNow; filterColor = FILTER_COLORS.W01; }
		else if (warning === "W02") { filterText = LABELS.filterReplaceNow; filterColor = FILTER_COLORS.W02; }
		else if (!Number.isFinite(days)) { filterText = LABELS.filterUnknown; }
		else {
			const left = Math.max(FILTER_DAYS - Math.round(days), 0);
			const replace = cleanings >= FILTER_CLEANINGS;
			filterText = `${replace ? LABELS.filterReplace : LABELS.filterClean} ${left} ${left === 1 ? LABELS.day : LABELS.days}`;
			filterColor = code === "none" ? FILTER_COLORS.ok : "";
		}
		if (filterColor) card.style.setProperty("--hru-filter-color", filterColor);
		else card.style.removeProperty("--hru-filter-color");
		setText(".foot .filter-text", filterText);

		const hours = num(this._s("runtime"));
		setText(".foot .runtime", Number.isFinite(hours) ? `${LABELS.runTime}: ${Math.round(hours).toLocaleString(this._hass.locale?.language)} h` : "");
	}
}

if (!customElements.get("hru300-card")) {
	customElements.define("hru300-card", Hru300Card);
	window.customCards = window.customCards || [];
	window.customCards.push({ type: "hru300-card", name: "HRU ECO 300", description: "The air through the unit, with its temperatures, valves, filter, and the CO₂ of each zone." });
	console.info(`%c hru300-card %c v${VERSION} `, "background:#03a9f4;color:#fff", "");
}
