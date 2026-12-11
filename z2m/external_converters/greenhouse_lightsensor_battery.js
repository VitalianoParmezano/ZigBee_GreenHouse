const exposes = require('zigbee-herdsman-converters/lib/exposes');
const e = exposes.presets;
const ea = exposes.access;

function voltageToPercent(voltageVolts) {
    if (typeof voltageVolts !== 'number' || Number.isNaN(voltageVolts)) {
        return undefined;
    }

    const vMin = 3;
    const vMax = 4.2;

    const pct = ((voltageVolts - vMin) / (vMax - vMin)) * 100;
    return Math.max(0, Math.min(100, Math.round(pct)));
}

const fzLocal = {
    illuminance: {
        cluster: 'msIlluminanceMeasurement',
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg, publish, options, meta) => {
            const raw = msg.data.measuredValue;
            if (raw === undefined || raw === 0xFFFF) return;

            const lux = Math.pow(10, (raw - 1) / 10000);
            return { illuminance: Math.round(lux * 100) / 100 };
        },
    },


    battery: {
        cluster: 'genPowerCfg',
        type: ['attributeReport', 'readResponse'],
        convert: (model, msg, publish, options, meta) => {
            const voltageRaw = msg.data.batteryVoltage ?? msg.data[0x0020];

            if (voltageRaw === undefined || voltageRaw === 0xFF) {
                return undefined;
            }

            const volts = Math.round((voltageRaw / 10) * 100) / 100;

            return {
                battery_voltage: volts,
                battery: voltageToPercent(volts),
            };
        },
    },

};

const definition = {
    zigbeeModel: ['GreenHouse_LightSensor_Battery'],
    model: 'GreenHouse_LightSensor_Battery',
    vendor: 'ESV',
    description: 'Датчик освітленості з акумулятором',

    fromZigbee: [
        fzLocal.illuminance,
        fzLocal.battery,
    ],

    toZigbee: [],

    exposes: [
        e.numeric('illuminance', ea.STATE)
            .withUnit('lx')
            .withDescription('Виміряна освітленість'),

        e.numeric('battery', ea.STATE)
            .withUnit('%')
            .withDescription('Залишок заряду акумулятора'),

        e.numeric('battery_voltage', ea.STATE)
            .withUnit('V')
            .withDescription('Напруга акумулятора'),
    ],
};

module.exports = definition;



