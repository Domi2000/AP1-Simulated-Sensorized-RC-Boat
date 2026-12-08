#ifndef GPS_SUBSYSTEM_H
#define GPS_SUBSYSTEM_H

#include <Arduino.h>

struct GpsFix {
    bool valid;
    float latitude;
    float longitude;
    float elevationM;
    byte satellites;
    float hdop;
};

void initGps(byte greenLedPin, byte redLedPin, bool allowInvalidLocations = true);
void setAllowInvalidLocations(bool allowInvalid);
bool getAllowInvalidLocations();

bool updateGpsFix();
bool hasValidGpsFix();

float getLatitude();
float getLongitude();
float getElevation();

#endif // GPS_SUBSYSTEM_H