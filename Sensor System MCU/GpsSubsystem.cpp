#include <Arduino.h>
#include <avr/pgmspace.h>
#include "GpsSubsystem.h"

namespace {
constexpr byte INVALID_CYCLE_PERIOD = 100; // 1 invalid fix every 100 attempts when enabled
constexpr float DEFAULT_ELEVATION_M = 43.0f;

struct CoordinatePoint {
    float latitude;
    float longitude;
    float elevationM;
};

const CoordinatePoint COORDINATE_ARRAY[] PROGMEM = {
    {45.439829f, -75.937442f, DEFAULT_ELEVATION_M},
    {45.425132f, -75.924567f, DEFAULT_ELEVATION_M},
    {45.419349f, -75.914268f, DEFAULT_ELEVATION_M},
    {45.410191f, -75.900363f, DEFAULT_ELEVATION_M},
    {45.408021f, -75.893153f, DEFAULT_ELEVATION_M},
    {45.404767f, -75.887660f, DEFAULT_ELEVATION_M},
    {45.401031f, -75.878734f, DEFAULT_ELEVATION_M},
    {45.398379f, -75.870494f, DEFAULT_ELEVATION_M},
    {45.395449f, -75.866208f, DEFAULT_ELEVATION_M},
    {45.391699f, -75.877756f, DEFAULT_ELEVATION_M},
    {45.402443f, -75.901285f, DEFAULT_ELEVATION_M},
    {45.412678f, -75.913987f, DEFAULT_ELEVATION_M},
    {45.426154f, -75.928134f, DEFAULT_ELEVATION_M},
    {45.436487f, -75.937805f, DEFAULT_ELEVATION_M},
    {45.441956f, -75.947043f, DEFAULT_ELEVATION_M},
};

constexpr size_t COORDINATE_COUNT = sizeof(COORDINATE_ARRAY) / sizeof(COORDINATE_ARRAY[0]);

byte gpsGreenLedPin = 255;
byte gpsRedLedPin = 255;
bool allowInvalidFixes = true;

unsigned long attemptNumber = 0;
unsigned long validFixNumber = 0;
size_t currentCoordIndex = 0;

GpsFix latestFix = {
    false,
    0.0f,
    0.0f,
    0.0f,
    0,
    99.9f
};

void updateGpsLeds(bool valid) {
    if (gpsGreenLedPin != 255) {
        digitalWrite(gpsGreenLedPin, valid ? HIGH : LOW);
    }
    if (gpsRedLedPin != 255) {
        digitalWrite(gpsRedLedPin, valid ? LOW : HIGH);
    }
}

float readLatitude(size_t index) {
    return pgm_read_float(&COORDINATE_ARRAY[index].latitude);
}

float readLongitude(size_t index) {
    return pgm_read_float(&COORDINATE_ARRAY[index].longitude);
}

float readElevation(size_t index) {
    return pgm_read_float(&COORDINATE_ARRAY[index].elevationM);
}
} // namespace

void initGps(byte greenLedPin, byte redLedPin, bool allowInvalidLocations) {
    gpsGreenLedPin = greenLedPin;
    gpsRedLedPin = redLedPin;
    allowInvalidFixes = allowInvalidLocations;
    currentCoordIndex = 0;

    if (gpsGreenLedPin != 255) {
        pinMode(gpsGreenLedPin, OUTPUT);
        digitalWrite(gpsGreenLedPin, LOW);
    }
    if (gpsRedLedPin != 255) {
        pinMode(gpsRedLedPin, OUTPUT);
        digitalWrite(gpsRedLedPin, LOW);
    }
}

void setAllowInvalidLocations(bool allowInvalid) {
    allowInvalidFixes = allowInvalid;
}

bool getAllowInvalidLocations() {
    return allowInvalidFixes;
}

bool updateGpsFix() {
    attemptNumber++;

    GpsFix fix;
    if (allowInvalidFixes) {
        byte positionInCycle = static_cast<byte>((attemptNumber - 1) % INVALID_CYCLE_PERIOD);
        fix.valid = (positionInCycle != (INVALID_CYCLE_PERIOD - 1));
    } else {
        fix.valid = true;
    }

    if (!fix.valid) {
        fix.latitude = 0.0f;
        fix.longitude = 0.0f;
        fix.elevationM = 0.0f;
        fix.satellites = 0;
        fix.hdop = 99.9f;
    } else {
        if (validFixNumber > 0) {
            currentCoordIndex = (currentCoordIndex + 1) % COORDINATE_COUNT;
        }
        validFixNumber++;

        fix.latitude = readLatitude(currentCoordIndex);
        fix.longitude = readLongitude(currentCoordIndex);
        fix.elevationM = readElevation(currentCoordIndex);
        fix.satellites = static_cast<byte>(7 + (validFixNumber % 4));
        fix.hdop = 1.1f + static_cast<float>(validFixNumber % 3) * 0.2f;
    }

    latestFix = fix;
    updateGpsLeds(latestFix.valid);
    return latestFix.valid;
}

bool hasValidGpsFix() {
    return latestFix.valid;
}

float getLatitude() {
    return latestFix.latitude;
}

float getLongitude() {
    return latestFix.longitude;
}

float getElevation() {
    return latestFix.elevationM;
}