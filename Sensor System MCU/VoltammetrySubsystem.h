#ifndef VOLTAMMETRY_SUBSYSTEM_H
#define VOLTAMMETRY_SUBSYSTEM_H

#include <Arduino.h>
#include <math.h>

// ============================================================
// 1. System Configuration
// ============================================================

constexpr int VOLTAMMETRY_NUM_POINTS = 5;
constexpr uint32_t VOLTAMMETRY_REPORT_MS = 1000;

constexpr float VOLTAMMETRY_ADC_MAX = 1023.0f;
constexpr float VOLTAMMETRY_VREF = 5.0f;

constexpr float VOLTAMMETRY_TARGET_LOW = -0.65f;
constexpr float VOLTAMMETRY_TARGET_HIGH = -0.55f;

constexpr float VOLTAMMETRY_MAX_PPM = 5.0f;
constexpr float VOLTAMMETRY_SLOPE = 2.0f;
constexpr float VOLTAMMETRY_INTERCEPT = 1.0f;
constexpr float VOLTAMMETRY_MIN_PROMINENCE = 0.30f;

// ============================================================
// 2. Data Structures
// ============================================================

struct ScanPacket {
    float potential[VOLTAMMETRY_NUM_POINTS];
    float current[VOLTAMMETRY_NUM_POINTS];
    bool samplePresent[VOLTAMMETRY_NUM_POINTS];
    bool transportOK;
};

struct Result {
    bool valid;
    float potential;
    float peak_uA;
    float ppm;
    const char *reason;
};

// ============================================================
// 3. Function Declarations
// ============================================================

void initVoltammetryAdc(int adcPin);
void configureVirtualElectrodes();
void requestVirtualSWV();
ScanPacket makeVirtualMeasurement(float injectedPpm);
Result evaluate(const ScanPacket &packet, float slope, float intercept);
Result processPacket(const ScanPacket &packet);
float runMeasurementCycle();

#endif // VOLTAMMETRY_SUBSYSTEM_H