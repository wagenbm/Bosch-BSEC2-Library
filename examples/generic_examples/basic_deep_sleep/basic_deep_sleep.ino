/**
 * BSEC2 in ultra low power mode (one measurement every 300 s) with ESP32 deep sleep in between.
 *
 * - The supply of the BME68x must stay on during deep sleep.
 * - Only BSEC_SAMPLE_RATE_ULP is suitable. Keep the wake-up interval at 300 s (BSEC tolerates about +/- 5 %).
 * - Measure first, start WiFi afterwards: this keeps the timing and avoids heating up the sensor.
 */
#include <Arduino.h>
#include <Preferences.h>
#include <bsec2.h>

#define STATE_SAVE_CYCLES   72  /* Backup of the calibration in the flash every 6 hours */

/* Survives deep sleep, but not a reset or power loss */
RTC_DATA_ATTR bsecSleepMemory sleepMemory;
RTC_DATA_ATTR uint32_t cyclesSinceSave = 0;

Bsec2 envSensor;
Preferences prefs;

bsecSensor sensorList[] = {
    BSEC_OUTPUT_IAQ,
    BSEC_OUTPUT_STATIC_IAQ,
    BSEC_OUTPUT_CO2_EQUIVALENT,
    BSEC_OUTPUT_BREATH_VOC_EQUIVALENT,
    BSEC_OUTPUT_STABILIZATION_STATUS,
    BSEC_OUTPUT_RUN_IN_STATUS,
    BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE,
    BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY,
    BSEC_OUTPUT_RAW_PRESSURE
};

void printStatus(const char *step)
{
    Serial.printf("%s: BSEC status %d, BME68x status %d\n", step, (int) envSensor.status, (int) envSensor.sensor.status);
}

/* Only needed after power on or reset. Not after deep sleep, there everything is still in the sleep memory */
bool coldStart()
{
    uint8_t state[BSEC_MAX_STATE_BLOB_SIZE];

    prefs.begin("bsec", true);
    const bool hasState = prefs.getBytes("state", state, sizeof(state)) == sizeof(state);
    prefs.end();

    /* A rejected backup is no reason to stop, BSEC just calibrates from scratch */
    if (hasState && !envSensor.setState(state))
        printStatus("setState");

    return envSensor.updateSubscription(sensorList, ARRAY_LEN(sensorList), BSEC_SAMPLE_RATE_ULP);
}

void saveCalibration()
{
    uint8_t state[BSEC_MAX_STATE_BLOB_SIZE];

    if (++cyclesSinceSave < STATE_SAVE_CYCLES || envSensor.getData(BSEC_OUTPUT_IAQ).accuracy < 3)
        return;

    if (envSensor.getState(state))
    {
        prefs.begin("bsec", false);
        prefs.putBytes("state", state, sizeof(state));
        prefs.end();
        cyclesSinceSave = 0;
    }
}

void setup()
{
    Serial.begin(115200);
    Wire.begin();

    envSensor.attachSleepMemory(sleepMemory);   /* before begin() */

    bool ok = envSensor.begin(BME68X_I2C_ADDR_LOW, Wire);
    if (ok && !envSensor.isResumed())
        ok = coldStart();

    envSensor.setTemperatureOffset(TEMP_OFFSET_ULP);

    if (ok && envSensor.measure())
    {
        const bsecData iaq = envSensor.getData(BSEC_OUTPUT_IAQ);

        Serial.printf("IAQ %.1f, accuracy %u, run-in %d, %.2f degC, %.1f %%\n", iaq.signal, iaq.accuracy,
                (int) envSensor.getData(BSEC_OUTPUT_RUN_IN_STATUS).signal,
                envSensor.getData(BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_TEMPERATURE).signal,
                envSensor.getData(BSEC_OUTPUT_SENSOR_HEAT_COMPENSATED_HUMIDITY).signal);
        saveCalibration();
    }
    else
    {
        printStatus("No data");
    }

    /* Start WiFi and transmit the data here */

    Serial.flush();
    esp_deep_sleep(envSensor.prepareSleep());
}

void loop()
{
}
