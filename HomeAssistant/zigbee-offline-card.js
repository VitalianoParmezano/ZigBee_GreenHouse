// ZigbeeOfflineCard - показує, які Zigbee-пристрої зараз офлайн.
//
// Дані - з availability-топіків zigbee2mqtt (Z2M публікує їх retained, тому одразу
// після підписки картка отримує поточний стан усіх пристроїв):
//
//   zigbee2mqtt/<friendly_name>/availability   {"state": "online" | "offline"}
//   (підтримується й старий формат - голий рядок online / offline)
//
// УВАГА: шаблон zigbee2mqtt/+ НЕ збігається з .../availability (це другий рівень
// топіка, '+' замінює рівно один рівень), тому підписка саме на
// zigbee2mqtt/+/availability.
//
// Щоб Z2M взагалі слав availability, у його налаштуваннях має бути
//   availability: true      (configuration.yaml)
//
// Назви беруться з групп: zigbee2mqtt/bridge/groups (retained) - у ньому
// members[].ieee_address вказує, до яких груп входить пристрій. Групи виду
// Zone_X_Channel_Y зводяться до зони ("Хатка X"), тож три канали одного пристрою
// дають ОДИН рядок, а не три. Група з іншою назвою друкується як є, пристрій без
// груп - своєю ieee-адресою.
//
// Конфіг картки (усе необов'язково):
//   type: custom:zigbee-offline-card
//   title: Пристрої офлайн
//   names:                                  # ieee-адреса -> назва (має пріоритет над групами)
//     "0x4831b7fffecf3f85": "Хатка 1 / Red"

const ZIGBEE_PREFIX = 'zigbee2mqtt';
const AVAILABILITY_TOPIC = `${ZIGBEE_PREFIX}/+/availability`;
const GROUPS_TOPIC = `${ZIGBEE_PREFIX}/bridge/groups`;
const DEFAULT_TITLE = 'Пристрої офлайн';
const ZONE_LABEL = 'Хатка'; // так само, як у greenhouse-zone-card

// ---- Розміри шрифтів (px) ----
const TITLE_FONT_SIZE = 18;
const TEXT_FONT_SIZE = 14;
const SMALL_FONT_SIZE = 12;

function escapeHtml(value) {
    return String(value)
        .replace(/&/g, '&amp;')
        .replace(/</g, '&lt;')
        .replace(/>/g, '&gt;')
        .replace(/"/g, '&quot;');
}

// "online" | "offline" | null (якщо формат не розпізнано)
function parseAvailability(payload) {
    const raw = String(payload ?? '').trim();
    if (raw === 'online' || raw === 'offline') return raw;
    try {
        const state = JSON.parse(raw)?.state;
        if (state === 'online' || state === 'offline') return state;
    } catch {
        // не JSON - ігноруємо
    }
    return null;
}

// Zone_3_Channel_1 -> { zone: 3, channel: 1 }, інакше null
function parseZoneChannel(name) {
    const m = /^Zone_(\d+)_Channel_(\d+)$/.exec(name);
    return m ? { zone: Number(m[1]), channel: Number(m[2]) } : null;
}

class ZigbeeOfflineCard extends HTMLElement {

    constructor() {
        super();
        this.config = {};
        this._unsub = null;
        this._unsubGroups = null;
        this._subscribed = false;
        this._renderQueued = false;
        // friendly_name (ieee) -> 'online' | 'offline'
        this._devices = {};
        // ieee-адреса -> [friendly_name груп, до яких входить пристрій]
        this._deviceGroups = {};
    }

    setConfig(config) {
        this.config = config || {};
        if (this.content) this._scheduleRender();
    }

    getGridOptions() {
        return {
            columns: 12,
            rows: 4,
            min_columns: 3,
            min_rows: 2,
        };
    }

    getCardSize() {
        return 3;
    }

    set hass(hass) {
        this._hass = hass;

        if (!this.content) {
            this._buildLayout();
        }

        if (!this._subscribed && this._hass && this._hass.connection) {
            this._subscribed = true;
            this._subscribe();
        }
    }

    async _subscribe() {
        try {
            this._unsub = await this._hass.connection.subscribeMessage(
                (message) => this._onAvailabilityMessage(message),
                { type: 'mqtt/subscribe', topic: AVAILABILITY_TOPIC }
            );
        } catch (err) {
            console.error('[ZigbeeOfflineCard] Не вдалось підписатись на availability:', err);
            this._subscribed = false; // повторна спроба при наступному set hass()
        }

        try {
            this._unsubGroups = await this._hass.connection.subscribeMessage(
                (message) => this._onGroupsMessage(message),
                { type: 'mqtt/subscribe', topic: GROUPS_TOPIC }
            );
        } catch (err) {
            console.error('[ZigbeeOfflineCard] Не вдалось підписатись на bridge/groups:', err);
        }
    }

    // zigbee2mqtt/bridge/groups: [{ friendly_name, id, members: [{ endpoint, ieee_address }] }, ...]
    _onGroupsMessage(message) {
        let groups;
        try {
            groups = JSON.parse(message.payload);
        } catch {
            return;
        }
        if (!Array.isArray(groups)) return;

        const map = {};
        for (const group of groups) {
            for (const member of group.members || []) {
                if (!member.ieee_address) continue;
                (map[member.ieee_address] ||= []).push(group.friendly_name);
            }
        }
        this._deviceGroups = map;
        this._scheduleRender();
    }

    // Назва для показу: names з конфігу > зони/групи з bridge/groups > ieee-адреса.
    // Канали зводяться до зони, тож 3 групи одного пристрою дають одну назву.
    _deviceLabel(id) {
        const names = this.config.names || {};
        if (names[id]) return names[id];

        const labels = [];
        for (const group of this._deviceGroups[id] || []) {
            const parsed = parseZoneChannel(group);
            const label = parsed ? `${ZONE_LABEL} ${parsed.zone}` : group;
            if (!labels.includes(label)) labels.push(label);
        }
        labels.sort((a, b) => a.localeCompare(b, 'uk', { numeric: true }));
        return labels.length ? labels.join(', ') : id;
    }

    // zigbee2mqtt/0x4831b7fffecf3f85/availability  {"state": "online"}
    _onAvailabilityMessage(message) {
        const parts = String(message.topic).split('/');
        if (parts.length !== 3 || parts[0] !== ZIGBEE_PREFIX || parts[2] !== 'availability') return;
        if (parts[1] === 'bridge') return;

        const state = parseAvailability(message.payload);
        if (!state) return;

        this._devices[parts[1]] = state;
        this._scheduleRender();
    }

    // Retained-повідомлення приходять пачкою одразу після підписки - малюємо
    // один раз за кадр, а не на кожне повідомлення.
    _scheduleRender() {
        if (this._renderQueued) return;
        this._renderQueued = true;
        requestAnimationFrame(() => {
            this._renderQueued = false;
            this._render();
        });
    }

    _buildLayout() {
        this.innerHTML = `
      <style>
        ha-card {
            height: 100%;
            padding: 16px;
            box-sizing: border-box;
            display: flex;
            flex-direction: column;
            gap: 12px;
            overflow: hidden;
        }
        .zo-header {
            display: flex;
            align-items: center;
            gap: 10px;
        }
        .zo-header ha-icon { --mdc-icon-size: 24px; }
        .zo-title {
            flex: 1;
            font-size: ${TITLE_FONT_SIZE}px;
            font-weight: 600;
        }
        .zo-counter {
            font-size: ${SMALL_FONT_SIZE}px;
            font-weight: 600;
            padding: 4px 10px;
            border-radius: 999px;
        }
        .zo-ok  { color: #4caf50; background: rgba(76, 175, 80, 0.15); border: 1px solid rgba(76, 175, 80, 0.4); }
        .zo-bad { color: #f44336; background: rgba(244, 67, 54, 0.15); border: 1px solid rgba(244, 67, 54, 0.4); }
        .zo-list {
            flex: 1;
            overflow-y: auto;
            display: flex;
            flex-direction: column;
        }
        .zo-item {
            display: flex;
            align-items: center;
            gap: 12px;
            padding: 8px 0;
            border-bottom: 1px solid rgba(255, 255, 255, 0.08);
        }
        .zo-item:last-child { border-bottom: none; }
        .zo-item ha-icon { color: #f44336; --mdc-icon-size: 20px; }
        .zo-item-name { font-size: ${TEXT_FONT_SIZE}px; font-weight: 600; }
        .zo-item-id {
            font-size: ${SMALL_FONT_SIZE}px;
            opacity: 0.6;
            font-family: monospace;
        }
        .zo-empty {
            flex: 1;
            display: flex;
            align-items: center;
            justify-content: center;
            text-align: center;
            font-size: ${TEXT_FONT_SIZE}px;
            opacity: 0.7;
        }
      </style>

      <ha-card>
        <div class="zo-header">
            <ha-icon id="zo-icon" icon="mdi:wifi"></ha-icon>
            <div class="zo-title" id="zo-title"></div>
            <div class="zo-counter" id="zo-counter"></div>
        </div>
        <div class="zo-list" id="zo-list"></div>
      </ha-card>
    `;
        this.content = this.querySelector('ha-card');
        this._render();
    }

    _render() {
        if (!this.content) return;

        const entries = Object.entries(this._devices).map(([id, state]) => ({
            id,
            state,
            label: this._deviceLabel(id),
        }));
        const offline = entries
            .filter((e) => e.state === 'offline')
            .sort((a, b) => a.label.localeCompare(b.label, 'uk', { numeric: true }));
        const total = entries.length;

        this.querySelector('#zo-title').textContent = this.config.title || DEFAULT_TITLE;

        const icon = this.querySelector('#zo-icon');
        const counter = this.querySelector('#zo-counter');
        const list = this.querySelector('#zo-list');

        if (total === 0) {
            icon.setAttribute('icon', 'mdi:wifi');
            counter.className = 'zo-counter';
            counter.textContent = '—';
            list.innerHTML = `<div class="zo-empty">Очікуємо дані про доступність пристроїв…</div>`;
            return;
        }

        counter.textContent = `${offline.length} / ${total}`;

        if (offline.length === 0) {
            icon.setAttribute('icon', 'mdi:wifi-check');
            icon.style.color = '#4caf50';
            counter.className = 'zo-counter zo-ok';
            list.innerHTML = `<div class="zo-empty">Усі пристрої онлайн</div>`;
            return;
        }

        icon.setAttribute('icon', 'mdi:wifi-off');
        icon.style.color = '#f44336';
        counter.className = 'zo-counter zo-bad';
        list.innerHTML = offline.map((e) => `
            <div class="zo-item">
                <ha-icon icon="mdi:wifi-off"></ha-icon>
                <div>
                    <div class="zo-item-name">${escapeHtml(e.label)}</div>
                    ${e.label !== e.id ? `<div class="zo-item-id">${escapeHtml(e.id)}</div>` : ''}
                </div>
            </div>
        `).join('');
    }

    disconnectedCallback() {
        if (this._unsub) {
            this._unsub();
            this._unsub = null;
        }
        if (this._unsubGroups) {
            this._unsubGroups();
            this._unsubGroups = null;
        }
        this._subscribed = false;
    }
}

customElements.define('zigbee-offline-card', ZigbeeOfflineCard);

window.customCards = window.customCards || [];
window.customCards.push({
    type: 'zigbee-offline-card',
    name: 'Zigbee Offline',
    description: 'Список Zigbee-пристроїв, які зараз офлайн (за availability з zigbee2mqtt)',
});
