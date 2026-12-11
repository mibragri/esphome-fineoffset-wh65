# SPDX-License-Identifier: GPL-2.0-or-later
"""Fine Offset WH65 receiver on top of ESPHome's cc1101 packet mode."""

import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import binary_sensor, cc1101, sensor
from esphome.const import (
    CONF_ID,
    CONF_TIMEOUT,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_HUMIDITY,
    DEVICE_CLASS_ILLUMINANCE,
    DEVICE_CLASS_PRECIPITATION,
    DEVICE_CLASS_SIGNAL_STRENGTH,
    DEVICE_CLASS_TEMPERATURE,
    DEVICE_CLASS_WIND_DIRECTION,
    DEVICE_CLASS_WIND_SPEED,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_MEASUREMENT_ANGLE,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_CELSIUS,
    UNIT_DECIBEL_MILLIWATT,
    UNIT_DEGREES,
    UNIT_LUX,
    UNIT_METER_PER_SECOND,
    UNIT_MILLIMETER,
    UNIT_PERCENT,
)
from esphome.core import TimePeriod

DEPENDENCIES = ["cc1101"]
AUTO_LOAD = ["sensor", "binary_sensor"]

CONF_CC1101_ID = "cc1101_id"
CONF_SENSOR_ID = "sensor_id"
CONF_TEMPERATURE = "temperature"
CONF_HUMIDITY = "humidity"
CONF_WIND_SPEED = "wind_speed"
CONF_WIND_GUST = "wind_gust"
CONF_WIND_DIRECTION = "wind_direction"
CONF_RAIN = "rain"
CONF_UV_INDEX = "uv_index"
CONF_ILLUMINANCE = "illuminance"
CONF_BATTERY_LOW = "battery_low"
CONF_SIGNAL_STRENGTH = "signal_strength"
CONF_ACTIVE_SENSOR_ID = "active_sensor_id"
CONF_FOREIGN_SENSOR_ID = "foreign_sensor_id"
CONF_PACKETS_RECEIVED = "packets_received"
CONF_PACKETS_REJECTED = "packets_rejected"
CONF_PACKETS_FOREIGN = "packets_foreign"
CONF_PACKETS_OTHER = "packets_other"
CONF_RADIO_OK = "radio_ok"

# The WH65 sends about every 16 s (rtl_433 fineoffset.c). A shorter timeout
# would blank the values between two regular packets.
MIN_TIMEOUT = TimePeriod(seconds=60)
MAX_TIMEOUT = TimePeriod(hours=24)

ns = cg.esphome_ns.namespace("fineoffset_wh65")
FineOffsetWh65 = ns.class_("FineOffsetWh65", cg.Component)


def _counter_schema():
    return sensor.sensor_schema(
        accuracy_decimals=0,
        state_class=STATE_CLASS_TOTAL_INCREASING,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    )


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(FineOffsetWh65),
        cv.GenerateID(CONF_CC1101_ID): cv.use_id(cc1101.CC1101Component),
        # Without sensor_id the first ID heard three times in a row is learned
        # and kept across restarts; it changes only through relearn().
        cv.Optional(CONF_SENSOR_ID): cv.hex_uint8_t,
        cv.Optional(CONF_TIMEOUT, default="5min"): cv.All(
            cv.positive_time_period_milliseconds, cv.Range(min=MIN_TIMEOUT, max=MAX_TIMEOUT)
        ),
        cv.Optional(CONF_TEMPERATURE): sensor.sensor_schema(
            unit_of_measurement=UNIT_CELSIUS,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_TEMPERATURE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_HUMIDITY): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_HUMIDITY,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_WIND_SPEED): sensor.sensor_schema(
            unit_of_measurement=UNIT_METER_PER_SECOND,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_WIND_SPEED,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_WIND_GUST): sensor.sensor_schema(
            unit_of_measurement=UNIT_METER_PER_SECOND,
            accuracy_decimals=2,
            device_class=DEVICE_CLASS_WIND_SPEED,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_WIND_DIRECTION): sensor.sensor_schema(
            unit_of_measurement=UNIT_DEGREES,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_WIND_DIRECTION,
            state_class=STATE_CLASS_MEASUREMENT_ANGLE,
        ),
        cv.Optional(CONF_RAIN): sensor.sensor_schema(
            unit_of_measurement=UNIT_MILLIMETER,
            accuracy_decimals=1,
            device_class=DEVICE_CLASS_PRECIPITATION,
            state_class=STATE_CLASS_TOTAL_INCREASING,
        ),
        cv.Optional(CONF_UV_INDEX): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_ILLUMINANCE): sensor.sensor_schema(
            unit_of_measurement=UNIT_LUX,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_ILLUMINANCE,
            state_class=STATE_CLASS_MEASUREMENT,
        ),
        cv.Optional(CONF_BATTERY_LOW): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_BATTERY,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_SIGNAL_STRENGTH): sensor.sensor_schema(
            unit_of_measurement=UNIT_DECIBEL_MILLIWATT,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_SIGNAL_STRENGTH,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_ACTIVE_SENSOR_ID): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_FOREIGN_SENSOR_ID): sensor.sensor_schema(
            accuracy_decimals=0,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
        cv.Optional(CONF_PACKETS_RECEIVED): _counter_schema(),
        cv.Optional(CONF_PACKETS_REJECTED): _counter_schema(),
        cv.Optional(CONF_PACKETS_FOREIGN): _counter_schema(),
        cv.Optional(CONF_PACKETS_OTHER): _counter_schema(),
        cv.Optional(CONF_RADIO_OK): binary_sensor.binary_sensor_schema(
            device_class=DEVICE_CLASS_CONNECTIVITY,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ),
    }
).extend(cv.COMPONENT_SCHEMA)

_SENSORS = (
    CONF_TEMPERATURE,
    CONF_HUMIDITY,
    CONF_WIND_SPEED,
    CONF_WIND_GUST,
    CONF_WIND_DIRECTION,
    CONF_RAIN,
    CONF_UV_INDEX,
    CONF_ILLUMINANCE,
    CONF_SIGNAL_STRENGTH,
    CONF_ACTIVE_SENSOR_ID,
    CONF_FOREIGN_SENSOR_ID,
    CONF_PACKETS_RECEIVED,
    CONF_PACKETS_REJECTED,
    CONF_PACKETS_FOREIGN,
    CONF_PACKETS_OTHER,
)
_SETTER = {
    CONF_ACTIVE_SENSOR_ID: "set_sensor_id_sensor",
    CONF_FOREIGN_SENSOR_ID: "set_foreign_sensor_id_sensor",
}

# What the decoder needs from the referenced cc1101 component. Anything else
# fails silently on the air: no packet ever reaches the decoder, or only noise.
_RADIO_REQUIREMENTS = {
    "packet_mode": True,
    "packet_length": 17,
    "crc_enable": False,
    "whitening": False,
    "manchester": False,
    "sync_mode": "16/16",
    "sync1": 0x2D,
    "sync0": 0xD4,
}


def _check_radio(radio_config):
    for key, wanted in _RADIO_REQUIREMENTS.items():
        if radio_config.get(key) != wanted:
            if isinstance(wanted, bool):
                shown = str(wanted).lower()
            elif key in ("sync1", "sync0"):
                shown = f"0x{wanted:02X}"
            else:
                shown = wanted
            raise cv.Invalid(
                f"fineoffset_wh65 needs '{key}: {shown}' on the cc1101 component",
                path=[key],
            )
    if radio_config.get("modulation_type") not in ("2-FSK", "GFSK"):
        raise cv.Invalid(
            "fineoffset_wh65 needs 'modulation_type: 2-FSK' on the cc1101 component",
            path=["modulation_type"],
        )
    return radio_config


FINAL_VALIDATE_SCHEMA = cv.Schema(
    {cv.Required(CONF_CC1101_ID): fv.id_declaration_match_schema(_check_radio)},
    extra=cv.ALLOW_EXTRA,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    radio = await cg.get_variable(config[CONF_CC1101_ID])
    cg.add(radio.register_listener(var))
    cg.add(var.set_radio(radio))
    if CONF_SENSOR_ID in config:
        cg.add(var.set_sensor_id(config[CONF_SENSOR_ID]))
    cg.add(var.set_timeout(config[CONF_TIMEOUT]))
    for key in _SENSORS:
        if key in config:
            sens = await sensor.new_sensor(config[key])
            cg.add(getattr(var, _SETTER.get(key, f"set_{key}_sensor"))(sens))
    for key in (CONF_BATTERY_LOW, CONF_RADIO_OK):
        if key in config:
            bs = await binary_sensor.new_binary_sensor(config[key])
            cg.add(getattr(var, f"set_{key}_binary_sensor")(bs))
