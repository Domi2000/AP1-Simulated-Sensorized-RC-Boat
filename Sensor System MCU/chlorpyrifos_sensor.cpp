#include <math.h>
#include "chlorpyrifos_sensor.h"
#include <Arduino.h>

float calibration_curve_ppb[] = { 1, 3, 10, 30, 90, 120}; // PPB
float calibration_curve_signal[6]; // Signal
int calibration_curve_size = 6;
float m, b; // Float and intercept

// Test cases to test the range of the calibration curve
float test_cases[] = {2820, 2700, 2465, 2320, 2248, 2117, 4000, 3050, 0, 1000 };
const int test_case_size = 10;
float test_case_values[test_case_size];

// Looped values to read during simulation
int simulated_chlorpyrifos_readings[] = {2825, 2760, 2425, 2340, 2278, 2152, 0, 2500, 2390, 4000};
int simulated_size = 10;
int reading_count = 0;

// Call to read the sensor
float chlorpyrifos_reading() {
  float ppb = ppb_log_fit(baseline_conductance*10000, simulated_chlorpyrifos_readings[(reading_count + 1) % 11], m, b);
  reading_count++;
  return ppb;
}

/* Find the signal based on given ppb values */
float calc_signal(float c) {
  float signal = max_drop * affinity * c / (1+affinity*c);
  return signal;
}

/* Find slope by least squares fit then find intercept */
void fit_log_line(const float *C, const float *S, int n, float *m, float *b)
{
    float sx = 0, sy = 0, sxx = 0, sxy = 0;

    for (int i = 0; i < n; i++) {
        float x = log10f(C[i]);
        sx  += x;          /* sum of x   */
        sy  += S[i];       /* sum of y   */
        sxx += x * x;      /* sum of x^2 */
        sxy += x * S[i];   /* sum of x*y */
    }

    *m = (n * sxy - sx * sy) / (n * sxx - sx * sx); // Slope
    *b = (sy - *m * sx) / n;  // Intercept
}

/* Log fitting values to the calibration curve */
float ppb_log_fit(float I0, float I, float m, float b)
{
    if (I == 0) {
      return -1; // Zero Guard
    } else if (I >= 3000 || I <= 2117) {
      return -2; // Outside of curve range
    } else {
      float S = (I0 - I) / I0;
      return powf(10.0f, (S - b) / m);
    }
}

/* Tests different ranges of values */
void run_test_cases(float *I, int size, float m, float b, float *tested_value) {
  for (int i=0; i<size;i++) {
    float ppb_calc = ppb_log_fit(baseline_conductance*10000, I[i],m, b);
    if (ppb_calc == 0) {
    
    } else {
      tested_value[i] = ppb_calc;
    }
  }
  
}

bool init_chlorpyrifos_sensor() {
  if (!init_calibration_curve()) {
    return false;
  }
  return true;
}

bool init_calibration_curve() {
  for (int i = 0; i <=calibration_curve_size -1; i++) {
    calibration_curve_signal[i] = calc_signal(calibration_curve_ppb[i]);
  }
  fit_log_line(calibration_curve_ppb,calibration_curve_signal,calibration_curve_size, &m, &b); // Least squares fit to find slope and intercept
  return true;
}


void chlorpyrifos_command() {
  Serial.println("Type T to run test cases, C to print slope and intercept, or D to print calibration curve values");
  if (Serial.available()) { 
    String in = Serial.readStringUntil('\n');
    Serial.print("Got: "); Serial.println(in);
    if (in == "T") {
      run_test_cases(test_cases, test_case_size, m, b, test_case_values);
      console_print( test_cases, test_case_values, test_case_size);
    } else if ( in == "C") {
        Serial.print("Slope: ");
        Serial.println(m);
        Serial.print(" Intercept: ");
        Serial.println(b);
    } else if (in == "D") {
      Serial.println("Calibration Curve Values: ");
      console_print( calibration_curve_signal, calibration_curve_ppb, 6);
    }
    } 
  }



// Prints table of signal and ppb values to console
void console_print(float *I, float *ppb_calc, int size) {
  Serial.println("#      |      Signal |  PPB");
  Serial.println("--------------------------");
  for (int i = 0; i<=size - 1; i++) {
  char cbuf[12], pbuf[10], line[48];
  dtostrf(I[i], 10, 2, cbuf);   // width 10, 2 decimals
  if (ppb_calc[i] == -1) {
    char errorMSG[] = "Error: Zero Guard";
    snprintf(line, sizeof(line), "%-6d | %s | %s", i, cbuf, errorMSG);
    Serial.println(line);
  } else if (ppb_calc[i] == -2) {
    char errorMSG[] = "Error: Beyond Calibration Curve Range";
    snprintf(line, sizeof(line), "%-6d | %s | %s", i, cbuf, errorMSG);
    Serial.println(line);
  } else {
    dtostrf(ppb_calc[i],      8, 2, pbuf);   // width 8, 2 decimals
    snprintf(line, sizeof(line), "%-6d | %s | %s", i, cbuf, pbuf);
    Serial.println(line);
  }
  }
}


