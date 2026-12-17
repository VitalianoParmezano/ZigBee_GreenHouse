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
// Конфіг картки (усе необов'язково):
//   type: custom:zigbee-offline-card
//   title: Пристрої офлайн
//   names:                                  # ieee-адреса -> зрозуміла назва
//     "0x4831b7fffecf3f85": "Хатка 1 / Red"

const ZIGBEE_PREFIX = 'zigbee2mqtt';
const AVAILABILITY_TOPIC = `${ZIGBEE_PREFIX}/+/availability`;
const DEFAULT_TITLE = 'Пристрої офлайн';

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

class ZigbeeOfflineCard extends HTMLElement {

    constructor() {
        super();
        this.config = {};
        this._unsub = null;
        this._subscribed = false;
        this._renderQueued = false;
        // friendly_name (ieee) -> 'online' | 'offline'
        this._devices = {};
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
    }

    // zigbee2mqtt/0x4831b7fffecf3f85/availability  {"state": "online"}
    _onAvailabilityMessage(message) {
        const parts = String(message.topic).split('/');
        if (parts.length !== 3 || parts[0] !== ZIGBEE_PREFIX || parts[2] !== 'availability') return;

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

        const names = this.config.names || {};
        const entries = Object.entries(this._devices).map(([id, state]) => ({
            id,
            state,
            label: names[id] || id,
        }));
        const offline = entries
            .filter((e) => e.state === 'offline')
            .sort((a, b) => a.label.localeCompare(b.label, 'uk'));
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
