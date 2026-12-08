#include <stdio.h>
#include <SD.h>
#include <LiquidCrystal.h>
#include <math.h>
#include "chlorpyrifos_sensor.h"
#include "VoltammetrySubsystem.h"
#include "GpsSubsystem.h"


const int PUMP_PIN = 4;       // Pump status light connected to digital pin 2

const int SD_CS_PIN = 10;      // CS pin for SD card

unsigned long sample_interval = 5000; // 5 seconds (in milliseconds)
bool sampling = false;        // Whether we are actively taking measurements
bool counting_down = false;   // Whether we are counting down to the next sample

unsigned long pump_interval = 2000; // 2 seconds (minimum pump runtime)
unsigned long reading_setup_interval = 2000; // 2 seconds (minimum time after pump startup)
bool pump_on = false;         

//LCD
// Initialize the LCD with the numbers of the interface pins
LiquidCrystal lcd(2, 9, 6, 8, 5, 3);

//GPS
float LAT = 0;
float LONG = 0;
float ELEVATION = 0;

const byte GPS_GREEN_LED_PIN = A5;
const byte GPS_RED_LED_PIN = A4;
const unsigned long GPS_INTERVAL_MS = 5000UL;
bool current_coord_valid = true;


int sample_number = 0;

String buffer = ""; // Buffer to accumulate incoming data (serial reads)

// Sensor and calculation variables
//General
const int ADC_MAX = 1023;
const float MAX_PPB = 50.0;
const float PPB_THRESHOLD = 3.3;

// Fluorescence quenching sensor
const int FLUORESCENCE_PIN = A3; // Fluorescence sensor connected to analog pin A0
const int EXCITATION_LIGHT_PIN = 7;
float fluorescence_voltage = 0;
float atrazine_concentration = 0;

// Conductometry sensor
const int CONDUCTOMETRY_PIN = A1;
float conductometry_voltage = 0;
float chlorpyrifos_concentration = 0;

// Voltametry sensor
const int VOLTAMETRY_PIN = A2;
float voltametry_voltage = 0;
float imidacloprid_concentration = 0;

void takeSamples() {
  fluorescence_voltage = analogRead(FLUORESCENCE_PIN);
  conductometry_voltage = analogRead(CONDUCTOMETRY_PIN);
  voltametry_voltage = analogRead(VOLTAMETRY_PIN);
}

void calculateConcentrations() {
  calculate_atrazine();
  calculate_chlorpyrifos();
  calculate_imidacloprid();
}

void calculate_atrazine(){
  fluorescence_voltage = constrain(fluorescence_voltage, 0, ADC_MAX);
  // Higher ADC = Higher concentration
  atrazine_concentration = (fluorescence_voltage / ADC_MAX) * MAX_PPB;
  atrazine_concentration = constrain(atrazine_concentration, 0.0, MAX_PPB);
}

void calculate_chlorpyrifos(){
//  conductometry_voltage = constrain(conductometry_voltage, 0, ADC_MAX);
//  chlorpyrifos_concentration = (conductometry_voltage / ADC_MAX) * MAX_PPB;
//  chlorpyrifos_concentration = constrain(chlorpyrifos_concentration, 0.0, MAX_PPB);
chlorpyrifos_concentration = chlorpyrifos_reading();
  if (chlorpyrifos_concentration <= 0) { //negative values are errors and will be mapped to zero
    chlorpyrifos_concentration = 0;
  }
}

void calculate_imidacloprid(){
//  voltametry_voltage = constrain(voltametry_voltage, 0, ADC_MAX);
//  imidacloprid_concentration = (voltametry_voltage / ADC_MAX) * MAX_PPB;
//  imidacloprid_concentration = constrain(imidacloprid_concentration, 0.0, MAX_PPB);
    imidacloprid_concentration = runMeasurementCycle();
}

String getTimestampString() {
  unsigned long totalSeconds = millis() / 1000UL;
  unsigned long hours = totalSeconds / 3600UL;
  unsigned long minutes = (totalSeconds % 3600UL) / 60UL;
  unsigned long seconds = totalSeconds % 60UL;

  char buf[16];
  snprintf(buf, sizeof(buf), "%02lu:%02lu:%02lu", hours, minutes, seconds);
  return String(buf);
}

void writeToFile() { //TODO add data.txt to project
 // Serial.println("Writing to file...");
  File dataFile = SD.open("data.txt", FILE_WRITE);
  if (dataFile) {
    dataFile.close();
    Serial.println("Write to file successful!");
  } else {
    Serial.println("Error opening data.txt!");
  }
}

void writeToSerial(){
  Serial.print("SAMPLE ");
  Serial.print(sample_number);
  Serial.print(": TIME: ");
  Serial.print(getTimestampString());
  Serial.print(", LAT/LONG/ALT: ");
  Serial.print(LAT, 6);
  Serial.print(",");
  Serial.print(LONG, 6);
  Serial.print(",");
  Serial.print(ELEVATION, 2);
  Serial.print(" ATRAZINE: ");
  Serial.print(atrazine_concentration, 4);
  Serial.print(" ppb,");
  Serial.print(" CHLORPYRIFOS: ");
  Serial.print(chlorpyrifos_concentration, 4);
  Serial.print(" ppb,");
  Serial.print(" IMIDACLOPRID: ");
  Serial.print(imidacloprid_concentration, 4);
  Serial.println(" ppb");
}

void updateGPSCoords(){
//  LAT += random(-5, 5);
//  LONG += random(-5, 5);
//  ELEVATION += random(-2, 2);
  current_coord_valid = updateGpsFix();
  if(current_coord_valid){
    LAT = getLatitude();
    LONG = getLongitude();
    ELEVATION = getElevation();
  }
}

void setup() {
 // Serial.begin(115200); // For debugging in Wokwi
  Serial.begin(9600);
  while (!Serial); 
  // Initialize SD card
  if (!SD.begin(SD_CS_PIN)) {
    Serial.println("SD card initialization failed!");
    while (1); // Halt if SD card fails
  }

  //Initialize GPS
  // Pass green LED pin, red LED pin, and whether occasional invalid fixes are allowed
  initGps(GPS_GREEN_LED_PIN, GPS_RED_LED_PIN, true);
  current_coord_valid = updateGpsFix();
  Serial.println("GPS Setup Complete");

  //Init chlorpyrifos sensor
  Serial.println("SD card initialized.");
  if (!init_chlorpyrifos_sensor()) {
    return; // If init fails
  };

  //Init imidacloprid sensor
  initVoltammetryAdc(VOLTAMETRY_PIN);
  configureVirtualElectrodes();

  // Set up the LCD's number of columns and rows:
  lcd.begin(16, 2);

  // Initialize pins
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW); // Ensure pump (status light) starts off

  Serial.println("Pesticide Sensor Setup Complete");
}

void loop() {

// Row 0: Lat and Lon (e.g., "45.42 -75.70")
lcd.setCursor(0, 0);
lcd.print(LAT, 2);
lcd.print(" ");
lcd.print(LONG, 2);

// Row 1: Elevation (e.g., "Alt: 70.00m")
lcd.setCursor(0, 1);
lcd.print("Alt: ");
lcd.print(ELEVATION, 2);
lcd.print("m");

  static unsigned long previous_time = millis();
  static unsigned long current_time = millis();
  static unsigned long pump_previous_time = millis();
  static unsigned long pump_current_time = millis();

  current_time = millis();

  // If controller sent a new sample interval, read it!
  // Check for incoming data
  while (Serial.available() > 0) {
    char receivedChar = Serial.read();
    // Add character to buffer
    buffer += receivedChar;
    // Check if we've received a complete line
    if (receivedChar == '\n') {
      buffer.trim(); // Remove whitespace and newline
      // Only process if it starts with "INTERVAL:"
      if (buffer.startsWith("INTERVAL:")) {
        // Extract the value after "INTERVAL:"
        String valueStr = buffer.substring(9);
        int newInterval = valueStr.toInt();

        Serial.print("New interval received: ");
        Serial.print(newInterval);
        Serial.println(" ms");

        sample_interval = newInterval;
      }
      // Clear buffer for next message
      buffer = "";
    }
  }


  if (!sampling && !counting_down) {
    counting_down = true; 
    previous_time = current_time;
    pump_previous_time = current_time;
  }

  if (counting_down) {
    updateGPSCoords();
    unsigned long elapsed_time = current_time - previous_time;
 //   Serial.print("Elapsed time: ");
 //   Serial.print(elapsed_time);
 //   Serial.println(" ms");

    if (!current_coord_valid) {
      Serial.println("GPS location unavailable, unable to take samples until connection has been established.");
    }
    else if (elapsed_time >= sample_interval) {
      counting_down = false;
      sampling = true; 
//      Serial.println("Starting pump to take samples!");
      digitalWrite(PUMP_PIN, HIGH); // Turn on the pump status light
      digitalWrite(EXCITATION_LIGHT_PIN, HIGH); // Turn on the fluo sensor's excitation light
      pump_on = true;
      pump_previous_time = current_time;
    }
  }

  if (sampling) {
    pump_current_time = millis();
    unsigned long pump_elapsed_time = pump_current_time - pump_previous_time;

    // Check if pump has been running for long enough to take samples
    if (pump_on && (pump_elapsed_time >= pump_interval)) {

      sample_number++;
      takeSamples(); // Take fluorescence measurement
      calculateConcentrations(); // Calculate atrazine concentration
      writeToFile(); // Write to SD card
      writeToSerial();

      sampling = false;
      pump_on = false; // Turn off the pump 
      digitalWrite(PUMP_PIN, LOW); 
      digitalWrite(EXCITATION_LIGHT_PIN, LOW); // Turn off the fluo sensor's excitation light

    }
  }

  delay(250); // Makes simulation run smoother
}


