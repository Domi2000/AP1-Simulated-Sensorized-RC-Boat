#include "VoltammetrySubsystem.h"

namespace {
constexpr float POTENTIALS[VOLTAMMETRY_NUM_POINTS] = {
    -0.80f,
    -0.70f,
    -0.60f,
    -0.50f,
    -0.40f
};

int configuredAdcPin = -1;
} // namespace

void initVoltammetryAdc(int adcPin)
{
    configuredAdcPin = adcPin;
    pinMode(configuredAdcPin, INPUT);
}

void configureVirtualElectrodes()
{
    // Hardware electrode configuration hook
}

void requestVirtualSWV()
{
    // Hardware SWV scan trigger hook
}

ScanPacket makeVirtualMeasurement(float injectedPpm)
{
    ScanPacket packet;
    packet.transportOK = true;

    for (int i = 0; i < VOLTAMMETRY_NUM_POINTS; i++)
    {
        packet.potential[i] = POTENTIALS[i];
        packet.current[i] = (i == 1 || i == 3) ? 2.0f : 1.0f;
        packet.samplePresent[i] = true;
    }

    packet.current[2] = VOLTAMMETRY_INTERCEPT + VOLTAMMETRY_SLOPE * injectedPpm;
    return packet;
}

Result evaluate(const ScanPacket &packet,
                float slope,
                float intercept)
{
    Result result = {
        false,
        0.0f,
        0.0f,
        0.0f,
        "UNDETERMINED"
    };

    if (!packet.transportOK)
    {
        result.reason = "COMMUNICATION_TIMEOUT";
        return result;
    }

    if (!isfinite(slope) ||
        fabsf(slope) < 0.00001f ||
        !isfinite(intercept))
    {
        result.reason = "INVALID_CALIBRATION";
        return result;
    }

    int best = -1;

    for (int i = 0; i < VOLTAMMETRY_NUM_POINTS; i++)
    {
        if (!packet.samplePresent[i])
            continue;

        if (!isfinite(packet.potential[i]))
        {
            result.reason = "INVALID_POTENTIAL";
            return result;
        }

        if (packet.potential[i] < VOLTAMMETRY_TARGET_LOW ||
            packet.potential[i] > VOLTAMMETRY_TARGET_HIGH)
            continue;

        if (!isfinite(packet.current[i]))
        {
            result.reason = "INVALID_CURRENT";
            return result;
        }

        if (best < 0 ||
            packet.current[i] > packet.current[best])
        {
            best = i;
        }
    }

    if (best < 0)
    {
        result.reason = "MISSING_TARGET_SAMPLE";
        return result;
    }

    result.potential = packet.potential[best];
    result.peak_uA = packet.current[best];

    if (best == 0 ||
        best == VOLTAMMETRY_NUM_POINTS - 1 ||
        !packet.samplePresent[best - 1] ||
        !packet.samplePresent[best + 1])
    {
        result.reason = "CANNOT_CHECK_PEAK_SHAPE";
        return result;
    }

    if (!isfinite(packet.current[best - 1]) ||
        !isfinite(packet.current[best + 1]))
    {
        result.reason = "INVALID_CURRENT";
        return result;
    }

    float shoulder = fmaxf(
        packet.current[best - 1],
        packet.current[best + 1]
    );

    if (result.peak_uA - shoulder < VOLTAMMETRY_MIN_PROMINENCE)
    {
        result.reason = "NO_DISTINCT_LOCAL_PEAK";
        return result;
    }

    float concentration = (result.peak_uA - intercept) / slope;

    if (!isfinite(concentration) ||
        concentration < 0.0f ||
        concentration > VOLTAMMETRY_MAX_PPM)
    {
        result.reason = "OUTSIDE_CALIBRATION_RANGE";
        return result;
    }

    result.ppm = concentration;
    result.valid = true;
    result.reason = "VALID_SYNTHETIC_RESULT";

    return result;
}

Result processPacket(const ScanPacket &packet)
{
    return evaluate(packet, VOLTAMMETRY_SLOPE, VOLTAMMETRY_INTERCEPT);
}

float runMeasurementCycle()
{
    if (configuredAdcPin < 0)
    {
        return 0.0f;
    }

    int adc = analogRead(configuredAdcPin);
    float injectedPpm = VOLTAMMETRY_MAX_PPM * static_cast<float>(adc) / VOLTAMMETRY_ADC_MAX;

    requestVirtualSWV();

    ScanPacket packet = makeVirtualMeasurement(injectedPpm);
    Result result = processPacket(packet);

    return result.valid ? result.ppm : 0.0f;
}